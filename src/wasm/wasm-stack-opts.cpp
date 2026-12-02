/*
 * Copyright 2018 WebAssembly Community Group participants
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

//
// Operations on Stack IR.
//

#include <algorithm>
#include <ranges>

#include "ir/branch-utils.h"
#include "ir/iteration.h"
#include "ir/local-graph.h"
#include "ir/properties.h"
#include "pass.h"
#include "wasm-stack.h"
#include "wasm.h"

#ifndef STACK_OPT_DEBUG
#define STACK_OPT_DEBUG 0
#endif

namespace wasm {

struct StackIROptimizer::BlockScope {
  // An outer LocalSet value threaded into this block as an input parameter.
  struct ParamSet {
    // Index into `insts` of the eliminated LocalSet, used to sort parameters
    // into the order their values were pushed onto the stack.
    Index setIndex;
    // Value type of the parameter.
    Type type;
  };

  // Index into `insts` of the control-flow begin instruction, used to test
  // whether this scope was entered after a candidate LocalSet and to update
  // `insts[beginInstIndex]->params` on exit.
  Index beginInstIndex;
  // Outer value stack saved on scope entry and restored on scope exit.
  std::vector<Index> savedValues;
  // Eliminated outer LocalSets threaded across this block boundary.
  SmallVector<ParamSet, 2> paramSets;
  // Whether the current region of this scope is inside a Try or TryTable body.
  bool inTryBody = false;
};

struct StackIROptimizer::Local2StackState {
  LazyLocalGraph localGraph;
  std::unordered_set<LocalGet*> erasedGets;
  std::vector<BlockScope> scopeStack;
  // Number of enclosing Try bodies and TryTable bodies around the current
  // instruction.
  Index tryDepth = 0;

  explicit Local2StackState(Function* func) : localGraph(func) {}
};

StackIROptimizer::StackIROptimizer(Function* func,
                                   StackIR& insts,
                                   const PassOptions& passOptions,
                                   FeatureSet features,
                                   MixedArena* allocator)
  : func(func), insts(insts), passOptions(passOptions), features(features),
    allocator(allocator) {}

void StackIROptimizer::run() {
  dce();
  // FIXME: local2Stack is currently rather slow (due to localGraph),
  //        so for now run it only when really optimizing
  if (passOptions.optimizeLevel >= 3 || passOptions.shrinkLevel >= 1) {
    local2Stack();
  }
  removeUnneededBlocks();
  dce();
  vacuum();
}

void StackIROptimizer::dce() {
  // Remove code after an unreachable instruction: anything after it, up to the
  // next control flow barrier, can simply be removed.
  bool inUnreachableCode = false;
  for (Index i = 0; i < insts.size(); i++) {
    auto* inst = insts[i];
    if (!inst) {
      continue;
    }
    if (inUnreachableCode) {
      // Does the unreachable code end here?
      if (inst->isControlFlowBarrier()) {
        inUnreachableCode = false;
      } else {
        // We can remove this.
        removeAt(i);
      }
    } else if (inst->op == StackInst::Basic &&
               inst->origin->type == Type::unreachable) {
      inUnreachableCode = true;
    }
  }

  // Remove code before an Unreachable. Consider this:
  //
  //  (drop
  //   ..
  //  )
  //  (unreachable)
  //
  // The drop is not needed, as the unreachable puts the stack in the
  // polymorphic state anyhow. Note that we don't need to optimize anything
  // other than a drop here, as in general the Binaryen IR DCE pass will handle
  // everything else. A drop followed by an unreachable is the only thing that
  // pass cannot handle, as the structured form of Binaryen IR does not allow
  // removing such a drop, and so we can only do it here in StackIR.
  //
  // TODO: We can look even further back, say if there is another drop of
  //       something before, then we can remove that drop as well. To do that
  //       we'd need to inspect the stack going backwards.
  for (Index i = 1; i < insts.size(); i++) {
    auto* inst = insts[i];
    if (!inst || inst->op != StackInst::Basic ||
        !inst->origin->is<Unreachable>()) {
      continue;
    }

    // Look back past nulls.
    Index j = i - 1;
    while (j > 0 && !insts[j]) {
      j--;
    }

    auto*& prev = insts[j];
    if (prev && prev->op == StackInst::Basic && prev->origin->is<Drop>()) {
      prev = nullptr;
    }
  }
}

// Remove obviously-unneeded code.
void StackIROptimizer::vacuum() {
  // In the wasm binary format a nop is never needed. (In Binaryen IR, in
  // comparison, it is necessary e.g. in a function body or an if arm.)
  //
  // It is especially important to remove nops because we add nops when we
  // read wasm into Binaryen IR. That is, this avoids a potential increase in
  // code size.
  for (Index i = 0; i < insts.size(); i++) {
    auto*& inst = insts[i];
    if (inst && inst->origin->is<Nop>()) {
      inst = nullptr;
    }
  }
}

// Whether the local.get at getIndex is consumed by an operation whose operands
// can be swapped.
bool StackIROptimizer::isConsumedBySymmetricOp(Index getIndex) {
  Index k = getIndex + 1;
  while (k < insts.size() && !insts[k]) {
    ++k;
  }
  if (k >= insts.size()) {
    return false;
  }
  auto* inst = insts[k];
  if (inst->op != StackInst::Basic) {
    return false;
  }
  if (auto* binary = inst->origin->dynCast<Binary>()) {
    return Properties::isSymmetric(binary);
  }
  return inst->origin->is<RefEq>();
}

// If ordered properly, we can avoid a local.set/local.get pair,
// and use the value directly from the stack, for example
//    [..produce a value on the stack..]
//    local.set $x
//    [..much code..]
//    local.get $x
//    call $foo ;; use the value, foo(value)
// As long as the code in between does not modify $x, and has
// no control flow branching out, we can remove both the set
// and the get.
void StackIROptimizer::local2Stack() {
  // We use the localGraph to tell us if a get-set pair is indeed a set that is
  // read by that get, and only that get. Note that we run this on Binaryen IR,
  // so we are assuming that no previous opt has changed the interaction of
  // local operations.
  //
  // We use a lazy graph here as we only query in the rare case when we find a
  // set/get pair that looks optimizable.
  Local2StackState state(func);

  // We maintain a stack of relevant values. This contains:
  //  * a null for each actual value that the value stack would have
  //  * an index of each LocalSet that *could* be on the value
  //    stack at that location.
  std::vector<Index> values;
#if STACK_OPT_DEBUG
  std::cout << "func: " << func->name << '\n' << insts << '\n';
#endif
  for (Index instIndex = 0; instIndex < insts.size(); instIndex++) {
    auto* inst = insts[instIndex];
    if (!inst) {
      continue;
    }
    // First, consume values from the stack as required.
    auto consumed = getNumConsumedValues(inst);
#if STACK_OPT_DEBUG
    std::cout << "  " << instIndex << " : " << *inst << ", " << values.size()
              << " on stack, will consume " << consumed << "\n    ";
    for (auto s : values)
      std::cout << s << ' ';
    std::cout << '\n';
#endif
    // TODO: currently we run dce before this, but if we didn't, we'd need
    //       to handle unreachable code here - it's ok to pop multiple values
    //       there even if the stack is at size 0.
    while (consumed > 0) {
      assert(values.size() > 0);
      // Whenever we hit a possible stack value, kill it - it would
      // be consumed here, so we can never optimize to it.
      while (values.back() != null) {
        values.pop_back();
        assert(values.size() > 0);
      }
      // Finally, consume the actual value that is consumed here.
      values.pop_back();
      consumed--;
    }
    // After consuming, we can see what to do with this. First, handle
    // control flow.
    if (inst->isControlFlowBegin()) {
      assert(inst->params == Type::none);
      std::vector<Index> innerValues;
      if (features.hasMultivalue() && inst->origin->is<Block>()) {
        // Initialize `innerValues` with the contiguous suffix of candidate
        // LocalSets at the top of the outer stack so inner LocalGets can thread
        // them across Block entry as input parameters. Stop at the first
        // `null` (which represents an actual unnamed value already on the Wasm
        // value stack) because block parameters are popped from the top of the
        // stack at Block entry and cannot reach underneath an unconsumed stack
        // value.
        size_t start = values.size();
        while (start > 0 && values[start - 1] != null) {
          start--;
        }
        innerValues.assign(values.begin() + start, values.end());
      } else if (features.hasMultivalue() && inst->origin->is<Loop>() &&
                 tryParameterizeLoop(instIndex, values, state)) {
        // Push a placeholder representing the loop parameter passed on entry
        // and across the backedge so the first instruction inside the loop
        // observes it on the value stack.
        innerValues.push_back(null);
      }
      bool inTryBody = inst->origin->is<Try>() || inst->origin->is<TryTable>();
      if (inTryBody) {
        state.tryDepth++;
      }
      state.scopeStack.push_back({instIndex, std::move(values), {}, inTryBody});
      values = std::move(innerValues);
    } else if (inst->isControlFlowEnd()) {
      assert(!state.scopeStack.empty());
      auto scope = std::move(state.scopeStack.back());
      state.scopeStack.pop_back();
      if (scope.inTryBody) {
        assert(state.tryDepth > 0);
        state.tryDepth--;
      }
      if (!scope.paramSets.empty()) {
        // Inner LocalGets can be optimized in reverse stack order when consumed
        // by a symmetric operation, so sort by `setIndex` to match the order
        // the parameter values were pushed before Block entry.
        std::sort(scope.paramSets.begin(),
                  scope.paramSets.end(),
                  [](const auto& lhs, const auto& rhs) {
                    return lhs.setIndex < rhs.setIndex;
                  });
        std::vector<Type> paramTypes;
        paramTypes.reserve(scope.paramSets.size());
        for (const auto& param : scope.paramSets) {
          paramTypes.push_back(param.type);
        }
        insts[scope.beginInstIndex]->params = Type(paramTypes);
      }
      values = std::move(scope.savedValues);
    } else if (inst->isControlFlow()) {
      // Catch / CatchAll leave the try body; IfElse only switches arms.
      if (inst->op == StackInst::Catch || inst->op == StackInst::CatchAll) {
        assert(!state.scopeStack.empty());
        if (state.scopeStack.back().inTryBody) {
          state.scopeStack.back().inTryBody = false;
          assert(state.tryDepth > 0);
          state.tryDepth--;
        }
      }
      // Otherwise, in the middle of control flow, just clear it.
      values.clear();
    }
    // This is something we should handle, look into it.
    if ((inst->op == StackInst::Basic || inst->isControlFlowEnd()) &&
        inst->origin->type.isConcrete()) {
      bool optimized = false;
      // Do not optimize multivalue locals, since those will be better
      // optimized when they are visited in the binary writer and this
      // optimization would interfere with that one.
      if (auto* get = inst->origin->dynCast<LocalGet>();
          get && get->type.isSingle()) {
        // Use another local to clarify what instIndex means in this scope.
        auto getIndex = instIndex;

        // This is a potential optimization opportunity! See if we
        // can reach the set.
        if (values.size() > 0) {
          Index j = values.size() - 1;
          // If an actual value is in the way then the set's value is not on
          // top of the stack at the get. That is fine if exactly one value is
          // in the way and it is consumed together with the get by an
          // operation with interchangeable operands, as then the order does
          // not matter.
          bool intervening = false;
          while (1) {
            auto setIndex = values[j];
            if (setIndex == null) {
              if (intervening || !isConsumedBySymmetricOp(getIndex)) {
                // More than one value is in the way, or the value that is in
                // the way is not consumed together with the get: give up.
                break;
              }
              intervening = true;
              if (j == 0) {
                break;
              }
              j--;
              continue;
            }
            auto* set = insts[setIndex]->origin->cast<LocalSet>();
            if (set->index == get->index &&
                isSingleUseSetGetPair(setIndex, getIndex, state)) {
              // Do it! The set and the get can go away, the proper
              // value is on the stack.
#if STACK_OPT_DEBUG
              std::cout << "  stackify the get\n";
#endif
              insts[setIndex] = nullptr;
              insts[getIndex] = nullptr;
              state.erasedGets.insert(get);
              // Continuing on from here, replace this on the stack
              // with a null, representing a regular value. We
              // keep possible values above us active - they may
              // be optimized later, as they would be pushed after
              // us, and used before us, so there is no conflict.
              values[j] = null;
              threadSetAcrossBlocks(setIndex, get->type, state);
              optimized = true;
              break;
            }
            // We failed here. Can we look some more?
            if (j == 0) {
              break;
            }
            j--;
          }
        }
      }
      if (!optimized) {
        // This is an actual regular value on the value stack.
        values.push_back(null);
      }
    } else if (inst->origin->is<LocalSet>() &&
               inst->origin->type == Type::none) {
      // This set is potentially optimizable later, add to stack.
      values.push_back(instIndex);
    }
  }

  assert(state.scopeStack.empty() && state.tryDepth == 0);
  optimizeTupleTees(state.localGraph);
}

void StackIROptimizer::threadSetAcrossBlocks(Index setIndex,
                                             Type type,
                                             Local2StackState& state) {
  // Record the new block parameter on each crossed block, scanning from
  // innermost to outermost since `beginInstIndex` increases monotonically along
  // `state.scopeStack`.
  auto crossedScopes = state.scopeStack | std::views::reverse |
                       std::views::take_while([&](const auto& scope) {
                         return scope.beginInstIndex > setIndex;
                       });
  for (auto& scope : crossedScopes) {
    assert(insts[scope.beginInstIndex]->isControlFlowBegin() &&
           insts[scope.beginInstIndex]->origin->is<Block>());
    scope.paramSets.push_back({setIndex, type});
    auto savedIt = std::ranges::find(scope.savedValues, setIndex);
    if (savedIt != scope.savedValues.end()) {
      // `setIndex` is not necessarily at the back of `savedValues`: any
      // candidate sets pushed after `setIndex` sit above this value on the
      // outer stack at `BlockBegin` and would be consumed by the block if left
      // on the stack, so erase `setIndex` and everything above it. (`savedIt`
      // may already have been erased if an even deeper outer set was threaded
      // earlier in this block.)
      scope.savedValues.erase(savedIt, scope.savedValues.end());
    }
  }
}

bool StackIROptimizer::tryParameterizeLoop(Index loopBeginIdx,
                                           std::vector<Index>& values,
                                           Local2StackState& state) {
  auto* loopInst = insts[loopBeginIdx];
  auto* loop = loopInst->origin->cast<Loop>();
  if (!loop->name.is() || values.empty() || values.back() == null) {
    return false;
  }

  // Find the first non-null instruction inside the loop body, which must be
  // `local.get $localIdx`.
  Index bodyGetIdx = Index(-1);
  for (Index scanIdx = loopBeginIdx + 1; scanIdx < insts.size(); ++scanIdx) {
    auto* scanInst = insts[scanIdx];
    if (!scanInst) {
      continue;
    }
    if (scanInst->origin == loop && scanInst->isControlFlowEnd()) {
      break;
    }
    bodyGetIdx = scanIdx;
    break;
  }
  if (bodyGetIdx == Index(-1) || insts[bodyGetIdx]->isControlFlow()) {
    return false;
  }
  auto* bodyGet = insts[bodyGetIdx]->origin->dynCast<LocalGet>();
  if (!bodyGet) {
    return false;
  }
  Index localIdx = bodyGet->index;
  Type paramType = func->getLocalType(localIdx);
  if (!paramType.isSingle()) {
    return false;
  }

  // Search backwards through the contiguous suffix of candidate sets on top of
  // `values` for the most recent `local.set $localIdx`.
  size_t stackPos = values.size();
  Index entrySetIdx = Index(-1);
  LocalSet* entrySet = nullptr;
  while (stackPos > 0 && values[stackPos - 1] != null) {
    size_t candidatePos = stackPos - 1;
    Index candidateIdx = values[candidatePos];
    auto* candidateSet = insts[candidateIdx]->origin->cast<LocalSet>();
    if (candidateSet->index == localIdx) {
      stackPos = candidatePos;
      entrySetIdx = candidateIdx;
      entrySet = candidateSet;
      break;
    }
    stackPos--;
  }
  if (!entrySet) {
    return false;
  }

  // Scan the loop body to collect all reads of `localIdx` and find the sole
  // backedge branch to `loop->name`.
  Index branchUseCount = 0;
  Index brIdx = Index(-1);
  SmallVector<LocalGet*, 4> loopGets;
  for (Index scanIdx = loopBeginIdx + 1; scanIdx < insts.size(); ++scanIdx) {
    auto* scanInst = insts[scanIdx];
    if (!scanInst) {
      continue;
    }
    if (scanInst->origin == loop && scanInst->isControlFlowEnd()) {
      break;
    }
    assert(scanInst->origin);
    if (auto* loopGet = scanInst->origin->dynCast<LocalGet>();
        loopGet && loopGet->index == localIdx) {
      loopGets.push_back(loopGet);
    }
    // Only inspect `Basic` and `ControlFlowBegin` instructions so `TryTable`
    // and `Try` delimiters do not double-count scope-name uses.
    if (scanInst->op == StackInst::Basic || scanInst->isControlFlowBegin()) {
      BranchUtils::operateOnScopeNameUses(scanInst->origin, [&](Name& name) {
        if (name == loop->name) {
          branchUseCount++;
          brIdx = scanIdx;
        }
      });
    }
  }

  if (branchUseCount != 1 || brIdx == Index(-1) ||
      insts[brIdx]->isControlFlow()) {
    return false;
  }
  auto* backedgeBreak = insts[brIdx]->origin->dynCast<Break>();
  if (!backedgeBreak || backedgeBreak->name != loop->name ||
      backedgeBreak->condition || backedgeBreak->value) {
    return false;
  }

  // The immediately preceding instruction before `brIdx` inside the loop body
  // must be the backedge `local.set $localIdx`.
  Index backedgeSetIdx = Index(-1);
  for (ptrdiff_t scanIdx = ptrdiff_t(brIdx) - 1;
       scanIdx > ptrdiff_t(loopBeginIdx);
       --scanIdx) {
    if (insts[scanIdx]) {
      backedgeSetIdx = Index(scanIdx);
      break;
    }
  }
  if (backedgeSetIdx == Index(-1) || insts[backedgeSetIdx]->isControlFlow()) {
    return false;
  }
  auto* backedgeSet = insts[backedgeSetIdx]->origin->dynCast<LocalSet>();
  if (!backedgeSet || backedgeSet->isTee() || backedgeSet->index != localIdx) {
    return false;
  }

  // Verify via LocalGraph that `bodyGet` is only reached by `entrySet` and
  // `backedgeSet`.
  auto& sets = state.localGraph.getSets(bodyGet);
  if (sets.size() != 2 || !sets.contains(entrySet) ||
      !sets.contains(backedgeSet)) {
    return false;
  }

  // If neither set has any other active uses, remove the local operations
  // completely; otherwise replace the leading `local.get` with `local.tee` so
  // both `local.set`s are still eliminated.
  bool isSingleUse = hasOnlyActiveInfluence(entrySet, bodyGet, state) &&
                     hasOnlyActiveInfluence(backedgeSet, bodyGet, state);
  if (!isSingleUse && !allocator) {
    return false;
  }

  // When keeping the write via `local.tee` inside the loop, moving the write
  // past intervening instructions is unsafe if an external read can observe
  // `$localIdx` before reaching `bodyGet` (for example via an intervening read,
  // early exit, or catch handler).
  if (!isSingleUse) {
    size_t activeEntryInfluences = 0;
    const auto& entryInfluences = state.localGraph.getSetInfluences(entrySet);
    for (auto* infGet : entryInfluences) {
      if (!state.erasedGets.contains(infGet)) {
        activeEntryInfluences++;
      }
    }
    size_t inLoopEntryInfluences = 0;
    for (auto* loopGet : loopGets) {
      if (entryInfluences.contains(loopGet) &&
          !state.erasedGets.contains(loopGet)) {
        inLoopEntryInfluences++;
      }
    }
    if (inLoopEntryInfluences != activeEntryInfluences) {
      bool inTry = state.tryDepth > 0;
      size_t nextScopeIdx = state.scopeStack.size();
      while (nextScopeIdx > 0 &&
             state.scopeStack[nextScopeIdx - 1].beginInstIndex > entrySetIdx) {
        --nextScopeIdx;
      }
      for (Index scanIdx = entrySetIdx + 1; scanIdx < loopBeginIdx; ++scanIdx) {
        auto* scanInst = insts[scanIdx];
        if (!scanInst) {
          continue;
        }
        // Crossed enclosing Blocks entered after `entrySetIdx` are allowed;
        // any other control-flow delimiter belongs to an inner construct.
        if (nextScopeIdx < state.scopeStack.size() &&
            scanIdx == state.scopeStack[nextScopeIdx].beginInstIndex) {
          assert(scanInst->isControlFlowBegin() &&
                 scanInst->origin->is<Block>());
          nextScopeIdx++;
          continue;
        }
        if (inTry || scanInst->isControlFlow()) {
          return false;
        }
        if (auto* midGet = scanInst->origin->dynCast<LocalGet>();
            midGet && midGet->index == localIdx) {
          return false;
        }
        bool hasBranch = false;
        BranchUtils::operateOnScopeNameUses(scanInst->origin, [&](Name& name) {
          if (name.is()) {
            hasBranch = true;
          }
        });
        if (hasBranch) {
          return false;
        }
      }
      assert(nextScopeIdx == state.scopeStack.size());
    }
  }

  if (!canRemoveSet(entrySetIdx,
                    bodyGetIdx,
                    bodyGetIdx + 1,
                    isSingleUse ? Index(-1) : bodyGetIdx)) {
    return false;
  }

  threadSetAcrossBlocks(entrySetIdx, paramType, state);
  // Clear `entrySetIdx` and any candidate sets pushed above it on the entry
  // value stack so none of them can later be threaded past the loop entry.
  values.erase(values.begin() + stackPos, values.end());
  loopInst->params = paramType;
  insts[entrySetIdx] = nullptr;
  insts[backedgeSetIdx] = nullptr;
  if (isSingleUse) {
    insts[bodyGetIdx] = nullptr;
  } else {
    assert(bodyGet->type == paramType);
    auto* teeLocalSet = allocator->alloc<LocalSet>();
    teeLocalSet->index = localIdx;
    teeLocalSet->value = bodyGet;
    teeLocalSet->makeTee(paramType);
    insts[bodyGetIdx]->origin = teeLocalSet;
  }
  state.erasedGets.insert(bodyGet);
  return true;
}

void StackIROptimizer::optimizeTupleTees(LazyLocalGraph& localGraph) {
  // Optimize the simple case of a multivalue tee and extract. If an expression
  // returns a tuple, and that tuple is immediately consumed, we end up with
  // something like this:
  //
  //  local.tee $1
  //  tuple.extract 4 0
  //  local.get $1
  //  tuple.extract 4 1
  //  local.get $1
  //  tuple.extract 4 2
  //  local.get $1
  //  tuple.extract 4 3
  //
  // The tuple is teed, then we extract the components one by one. If no other
  // uses of the tee exist, we can just remove all of this.
  for (Index instIndex = 0; instIndex < insts.size(); instIndex++) {
    auto* inst = insts[instIndex];
    if (!inst) {
      continue;
    }
    auto* tee = inst->origin->dynCast<LocalSet>();
    if (!tee || !tee->type.isTuple()) {
      continue;
    }

    // The tee must be read by exactly the proper number of gets, and no more,
    // which is one less than the tuple size (the tee provides one get).
    auto size = tee->type.size();
    auto& setInfluences = localGraph.getSetInfluences(tee);
    if (setInfluences.size() != size - 1) {
      continue;
    }

    // This is a tee of a tuple. Look for the expected extracts/gets. Each
    // tuple index has 2 items.
    bool ok = true;
    for (Index i = 0; i < size; i++) {
      // Each tuple index has a pair of items.
      auto tupleIndexStart = instIndex + i * 2;
      if (tupleIndexStart + 1 >= insts.size()) {
        ok = false;
        break;
      }
      auto* first = insts[tupleIndexStart];
      auto* second = insts[tupleIndexStart + 1];
      if (!first || !second) {
        ok = false;
        break;
      }
      // The first tuple index has the tee (already validated). Others have a
      // get.
      if (i != 0) {
        auto* get = first->origin->dynCast<LocalGet>();
        if (!get || get->index != tee->index) {
          ok = false;
          break;
        }
      }
      // The second item of the pair is an extract.
      auto* extract = second->origin->dynCast<TupleExtract>();
      if (!extract || extract->index != i) {
        ok = false;
        break;
      }
    }
    // We will remove the tee at `instIndex` and the `2 * size - 1` following
    // extract/get instructions in `[instIndex + 1, instIndex + 2 * size)`.
    if (ok && canRemoveSet(instIndex, instIndex + 1, instIndex + 2 * size)) {
      // Optimize.
      for (Index i = 0; i < size * 2; i++) {
        insts[instIndex + i] = nullptr;
      }
    }
  }
}

// There may be unnecessary blocks we can remove: blocks without arriving
// branches are always ok to remove.
// TODO: A branch to a block in an if body can become a branch to that if body.
void StackIROptimizer::removeUnneededBlocks() {
  // First, find all branch targets.
  std::unordered_set<Name> targets;
  for (auto*& inst : insts) {
    if (inst) {
      BranchUtils::operateOnScopeNameUses(
        inst->origin, [&](Name& name) { targets.insert(name); });
    }
  }

  // Remove untargeted blocks.
  for (auto*& inst : insts) {
    if (!inst) {
      continue;
    }
    if (auto* block = inst->origin->dynCast<Block>()) {
      if (!block->name.is() || !targets.contains(block->name)) {
        // TODO optimize, maybe run remove-unused-names
        inst = nullptr;
      }
    }
  }
}

// Remove the instruction at index i. If the instruction
// is control flow, and so has been expanded to multiple
// instructions, remove them as well.
void StackIROptimizer::removeAt(Index i) {
  auto* inst = insts[i];
  insts[i] = nullptr;
  if (!inst->isControlFlow()) {
    return; // that was it
  }
  auto* origin = inst->origin;
  while (1) {
    i++;
    assert(i < insts.size());
    inst = insts[i];
    insts[i] = nullptr;
    if (inst && inst->origin == origin && inst->isControlFlowEnd()) {
      return; // that's it, we removed it all
    }
  }
}

Index StackIROptimizer::getNumConsumedValues(StackInst* inst) {
  if (inst->isControlFlow()) {
    // Control flow begin consumes input parameters (plus the condition for If).
    if (inst->isControlFlowBegin()) {
      return (inst->origin->is<If>() ? 1 : 0) + inst->params.size();
    }
    return 0;
  }
  // Otherwise, for basic instructions, just count the expression children.
  return ChildIterator(inst->origin).children.size();
}

// Check that `set` has `get` as its sole active influence so removing the
// pair preserves validation.
bool StackIROptimizer::hasOnlyActiveInfluence(LocalSet* set,
                                              LocalGet* get,
                                              Local2StackState& state) {
  size_t activeInfluences = 0;
  bool influencesGet = false;
  for (auto* infGet : state.localGraph.getSetInfluences(set)) {
    if (!state.erasedGets.contains(infGet)) {
      activeInfluences++;
      if (infGet == get) {
        influencesGet = true;
      }
    }
  }
  return influencesGet && activeInfluences == 1;
}

// Check that `set` at `setIndex` and `get` at `getIndex` form a single-use
// def-use pair whose removal preserves non-nullable local validation.
bool StackIROptimizer::isSingleUseSetGetPair(Index setIndex,
                                             Index getIndex,
                                             Local2StackState& state) {
  auto* set = insts[setIndex]->origin->cast<LocalSet>();
  auto* get = insts[getIndex]->origin->cast<LocalGet>();
  auto& sets = state.localGraph.getSets(get);
  if (sets.size() != 1 || *sets.begin() != set) {
    return false;
  }
  if (!hasOnlyActiveInfluence(set, get, state)) {
    return false;
  }
  // Only the single `local.get` at `getIndex` is removed with `setIndex`, so
  // pass the half-open range `[getIndex, getIndex + 1)`.
  return canRemoveSet(setIndex, getIndex, getIndex + 1);
}

// Given a local.set (or local.tee) at |setIndex| and a half-open range
// [removedStart, removedEnd) of instructions after it being removed along with
// it (which must contain all local.gets of that local that are being removed
// and no other local.gets; the range need not be adjacent to |setIndex| and
// may be inside nested blocks), see if we can remove them without breaking
// validation. Specifically, we must keep sets of non-defaultable locals that
// dominate a remaining get until the end of the block, such as here:
//
//  local.set 0    ;; Can we remove
//  local.get 0    ;; this pair?
//  if
//    local.set 0
//  else
//    local.set 0
//  end
//  local.get 0    ;; This get poses a problem.
//
// Logically the 2nd&3rd sets ensure a value is applied to the local before we
// read it, but the validation rules only track each set until the end of its
// scope, so the 1st set (before the if, in the pair) is necessary.
//
// The logic below is related to LocalStructuralDominance, but sharing code
// with it is difficult as this uses StackIR and not BinaryenIR, and it checks
// a particular set and the gets being removed with it.
//
// We are given the index of the set, the half-open range
// [removedStart, removedEnd) of removed instructions in |insts|, and an
// optional `coverIndex` where a covering `local.tee` will be inserted.
bool StackIROptimizer::canRemoveSet(Index setIndex,
                                    Index removedStart,
                                    Index removedEnd,
                                    Index coverIndex) {
  // The set must be before the removed instructions.
  assert(setIndex < removedStart);
  assert(removedStart <= removedEnd);

  auto* set = insts[setIndex]->origin->cast<LocalSet>();
  auto localType = func->getLocalType(set->index);
  if (func->isParam(set->index) || localType.isDefaultable()) {
    // This local cannot pose a problem for validation (params are always
    // initialized, and it is ok if defaultable locals are uninitialized).
    return true;
  }

  // Track the depth (in block/if/loop/etc. scopes) relative to our starting
  // point. Anything less deep than that is not interesting, as we can only
  // help things at our depth or deeper to validate.
  Index currDepth = 0;

  // Look for a different get than those in [removedStart, removedEnd) (since
  // those are being removed) which would stop validating without the set. While
  // doing so, note other sets that ensure validation even if our set is
  // removed. We track those in this stack of booleans, one for each scope,
  // which is true if another set covers us and ours is not needed.
  //
  // We begin in the current scope and with no other set covering us.
  std::vector<bool> coverStack = {false};

  // Track the total number of covers as well, for quick checking below.
  Index covers = 0;

  // TODO: We could look before us as well, but then we might end up scanning
  //       much of the function every time.
  for (Index i = setIndex + 1; i < insts.size(); i++) {
    auto* inst = insts[i];
    if (!inst) {
      continue;
    }
    if (inst->isControlFlowBegin()) {
      // A new scope begins.
      currDepth++;
      coverStack.push_back(false);
    } else if (inst->isControlFlowEnd()) {
      if (currDepth == 0) {
        // Less deep than the start, so we found no problem.
        return true;
      }
      currDepth--;

      if (coverStack.back()) {
        // A cover existed in the scope which ended.
        covers--;
      }
      coverStack.pop_back();
    } else if (inst->isControlFlowBarrier()) {
      // A barrier, like the else in an if-else, not only ends a scope but
      // opens a new one.
      if (currDepth == 0) {
        // Another scope with the same depth begins, but ours ended, so stop.
        return true;
      }

      if (coverStack.back()) {
        // A cover existed in the scope which ended.
        covers--;
      }
      coverStack.back() = false;
    } else if (i == coverIndex) {
      // A covering local.tee will be placed here, initializing the local for
      // the remainder of this scope.
      if (!coverStack.back()) {
        covers++;
        if (currDepth == 0) {
          return true;
        }
        coverStack.back() = true;
      }
    } else if (auto* otherSet = inst->origin->dynCast<LocalSet>()) {
      // We are covered in this scope henceforth.
      if (otherSet->index == set->index) {
        if (!coverStack.back()) {
          covers++;
          if (currDepth == 0) {
            // We have a cover at depth 0, so everything from here on out
            // will be covered.
            return true;
          }
          coverStack.back() = true;
        }
      }
    } else if (auto* otherGet = inst->origin->dynCast<LocalGet>()) {
      if (otherGet->index == set->index &&
          (i < removedStart || i >= removedEnd) && !covers) {
        // We found a get that might be a problem: it uses the same index, but
        // is not one of the gets we were told are being removed, and no other
        // set covers us.
        return false;
      }
    }
  }

  // No problem.
  return true;
}

// Identify which locals still have surviving LocalGet or LocalSet uses in
// StackIR. Returns an empty vector when local pruning is disabled or when all
// non-parameter locals remain used.
std::vector<bool> StackIROptimizer::getUsedLocals() {
  if ((passOptions.optimizeLevel < 3 && passOptions.shrinkLevel < 1) ||
      func->vars.empty()) {
    return {};
  }

  Index numParams = func->getVarIndexBase();
  Index numLocals = func->getNumLocals();
  std::vector<bool> used(numLocals, false);
  for (Index i = 0; i < numParams; ++i) {
    used[i] = true;
  }
  for (auto* inst : insts) {
    if (!inst) {
      continue;
    }
    assert(inst->origin);
    if (auto* get = inst->origin->dynCast<LocalGet>()) {
      assert(get->index < numLocals);
      used[get->index] = true;
    } else if (auto* set = inst->origin->dynCast<LocalSet>()) {
      assert(set->index < numLocals);
      used[set->index] = true;
    }
  }
  for (Index i = numParams; i < numLocals; ++i) {
    if (!used[i]) {
      return used;
    }
  }
  return {};
}

} // namespace wasm
