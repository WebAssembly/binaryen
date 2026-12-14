/*
 * Copyright 2026 WebAssembly Community Group participants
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

// Unconditionally make all ref params, locals, and struct fields (todo)
// nullable. This helps reduce code size by
// 1. Eliminating `ref.as_non_null`s - When --traps-never-happen, all
//    `ref.as_non_null`s can be eliminated, except on the boundary of things
//    that couldn't be relaxed e.g. imported function params. This is done
//    by --strip-refining-casts.
// 2. Allowing more locals to share a declaration group, since they can no
//    longer differ by nullability.
// 3. Exposing more opportunities for type merging by causing more function
//    signatures and struct/arrays to be identical.
//
// This pass does not strip redundant ref.as_non_nulls after definitions have
// been relaxed. Follow with --strip-refining-casts to do so.
//
// This pass strictly removes information so it should come near the end of
// Binaryen's pipeline.

#include <utility>
#include <variant>

#include "pass.h"
#include "wasm-builder.h"
#include "wasm.h"

#include "ir/child-typer.h"
#include "ir/intrinsics.h"
#include "ir/module-utils.h"
#include "ir/properties.h"
#include "ir/type-updating.h"
#include "ir/utils.h"
#include "support/graph_traversal.h"

namespace wasm {

namespace {

// Return the set of types that can't be relaxed, besides public types which are
// anyway ignored by GlobalTypeRewriter. The following and their supertypes are
// not relaxable:
// * Tag types, since it would require rewriting catch blocks
// * Types of functions that may be the target of @binaryen.js.called (unless
// --traps-never-happen)
// * Signatures for continuation types, since this would also require
//   rewriting blocks and accounting for constraints from cont.bind.
std::unordered_set<HeapType>
getUnrelaxableTypes(Module& wasm,
                    const std::unordered_set<Function*>& jsCalledFuncs) {
  std::unordered_set<HeapType> unrelaxableTypes;
  for (const auto& tag : wasm.tags) {
    unrelaxableTypes.insert(tag->type);
  }
  for (Function* func : jsCalledFuncs) {
    unrelaxableTypes.insert(func->type.getHeapType());
  }
  if (wasm.features.hasStackSwitching()) {
    for (auto type : ModuleUtils::collectHeapTypes(wasm)) {
      if (type.isContinuation()) {
        unrelaxableTypes.insert(type.getContinuation().type);
      }
    }
  }
  Graph unrelaxableTypesGraph(unrelaxableTypes.begin(),
                              unrelaxableTypes.end(),
                              [](const auto& push, HeapType t) {
                                if (auto super = t.getDeclaredSuperType()) {
                                  push(*super);
                                }
                              });
  unrelaxableTypes = unrelaxableTypesGraph.traverseDepthFirst();

  return unrelaxableTypes;
}

bool isSignatureRewritable(Function* func,
                           const std::unordered_set<Function*>& referencedFuncs,
                           const std::unordered_set<Function*>& jsCalledFuncs) {
  // The signatures of imported, exported, and (unless --traps-never-happen)
  // JS-called functions aren't changed to preserve the API boundary. Exported
  // functions are implicitly 'referenced' (i.e. they may be the target of a
  // call_ref even if they never appear in a ref.func), so no need to check that
  // a second time.
  //
  // Checking jsCalledFuncs here is usually redundant, since the annotation is
  // only meaningful if a reference to the function can escape somehow which is
  // already covered by `referencedFuncs`.
  return !func->imported() && !referencedFuncs.contains(func) &&
         !jsCalledFuncs.contains(func);
}

[[nodiscard]] bool makeSingleNullable(Type& t) {
  assert(!t.isTuple());
  if (t.isNonNullableRef()) {
    t = t.with(Nullability::Nullable);
    return true;
  }

  return false;
}

[[nodiscard]] bool makeNullable(Type& t) {
  if (!t.isTuple()) {
    return makeSingleNullable(t);
  }

  Tuple newType;
  bool changed = false;
  for (Type element : t.getTuple()) {
    changed |= makeNullable(element);
    newType.push_back(element);
  }

  if (changed) {
    t = newType;
  }
  return changed;
}

void insertRefAsNonNull(Expression** curr, Builder& builder) {
  // unreachable also doesn't need a change
  if (!(*curr)->type.isNullableRef()) {
    return;
  }
  *curr = builder.makeRefAs(RefAsOp::RefAsNonNull, *curr);
}

struct InsertRefAsNonNull
  : PostWalker<InsertRefAsNonNull,
               UnifiedExpressionVisitor<InsertRefAsNonNull>> {
  using Super = PostWalker<InsertRefAsNonNull,
                           UnifiedExpressionVisitor<InsertRefAsNonNull>>;
  struct Typer : ChildTyper<Typer> {
    using Super = ChildTyper<Typer>;
    using Super::note;

    const PassOptions& passOptions;

    Typer(const PassOptions& passOptions, Module& module, Function* func)
      : ChildTyper(module, func), passOptions(passOptions) {}

    Expression** getFallthroughPtr(Expression** currp) {
      while (true) {
        // Try's type is the LUB of its body and catch bodies, so fixing the
        // body alone does not necessarily make the try non-null.
        if ((*currp)->is<Try>()) {
          return currp;
        }
        Expression** nextp = Properties::getImmediateFallthroughPtr(
          currp, passOptions, wasm, Properties::FallthroughBehavior::NoTeeBrIf);
        if (nextp == currp) {
          return currp;
        }
        currp = nextp;
      }
    }

    // Insert ref.as_non_null as needed when an expression's parent demands it.
    // Most of the complexity here is for handling tuple-typed expressions.
    // For single (non-tuple) types, we just insert ref.as_non_null when the
    // child is nullable and the parent is not e.g.
    //
    //   (global $g (ref any))
    //   ;; $nullable was relaxed, requires ref.as_non_null
    //   (global.set $g (local.get $nullable))
    //
    // For tuple constraints, it's more complicated since we can't wrap tuple
    // expressions in ref.as_non_null. Instead we need to rebuild the tuple
    // with the correct nullability of its arguments.
    // In general this requires us to create a scratch local and rebuild the
    // tuple:
    //
    //   ;; e.g. element 1 must be non-null here.
    //   (local $scratch)
    //   (local.set $scratch (.. some tuple expr ..))
    //   (tuple.make 2
    //     (tuple.extract 0 (local.get $scratch)))
    //     (tuple.extract 1 (ref.as_non_null (local.get $scratch))))
    //
    // We also implement some special-casing. When the expression is already
    // a tuple.make, we don't use a scratch local and insert ref.as_non_null
    // directly to its arguments. When the expression is a local.get or
    // local.tee, we re-use it as our scratch local and still rebuild with
    // tuple.make.
    void note(Expression** currp, Constraints constraints) {
      assert(!constraints.empty());
      if ((*currp)->type == Type::unreachable) {
        return;
      }

      // Semantically bools, using uint8_t because SmallVector doesn't allow
      // bool.
      SmallVector<uint8_t, 5> demandsNonNull(constraints.size());
      for (size_t i = 0; i < demandsNonNull.size(); i++) {
        demandsNonNull[i] = std::visit(
          overloaded{[](const Type& type) { return type.isNonNullableRef(); },
                     [](Index) { return false; },
                     [](const VarRef& var) {
                       return std::visit(overloaded{
                                           [](Index) { return false; },
                                           [](Nullability nullability) {
                                             // A polymorphic expression
                                             // demanded a non-null. This can't
                                             // actually happen today.
                                             return nullability ==
                                                    Nullability::NonNullable;
                                           },
                                         },
                                         var.null);
                     }},
          constraints[i]);
      }

      Builder builder(wasm);
      if (constraints.size() == 1) {
        // `insertRefAsNonNull` doesn't insert a ref.as_non_null if the
        // fallthrough is non-nullable. However we need to check the type of
        // currp as well since e.g. br_on_null is a fallthrough and we'd
        // otherwise insert a ref.as_non_null which would cause a trap rather
        // than branching as intended.
        if (demandsNonNull[0] && (*currp)->type.isNullableRef()) {
          currp = getFallthroughPtr(currp);
          insertRefAsNonNull(currp, builder);
        }

        return;
      }

      assert(constraints.size() > 1);
      assert((*currp)->type.isTuple());

      bool requiresFixup = false;
      const Tuple& currType = (*currp)->type.getTuple();
      for (size_t i = 0; i < currType.size(); i++) {
        if (demandsNonNull[i] && currType[i].isNullableRef()) {
          requiresFixup = true;
          break;
        }
      }
      if (!requiresFixup) {
        return;
      }

      currp = getFallthroughPtr(currp);

      if (auto* tupleMake = (*currp)->dynCast<TupleMake>(); tupleMake) {
        // Add ref.as_non_null as needed for tuple.make args
        for (size_t i = 0; i < tupleMake->operands.size(); ++i) {
          if (demandsNonNull[i]) {
            insertRefAsNonNull(&tupleMake->operands[i], builder);
          }
        }

        tupleMake->finalize();
        return;
      }
      // This is a tuple expression, but not a tuple.make. Introduce a scratch
      // local and rebuild the tuple with tuple.make + tuple.extract, with
      // ref.as_non_null inserted as needed.
      //
      // If this is already a local.get/local.tee of a tuple, avoid introducing
      // a duplicate scratch local.
      Index scratch;
      Type scratchType = (*currp)->type;
      LocalSet* setScratch = nullptr;
      if (auto* localGet = (*currp)->dynCast<LocalGet>(); localGet) {
        scratch = localGet->index;
      } else if (auto* localSet = (*currp)->dynCast<LocalSet>();
                 localSet && localSet->isTee()) {
        scratch = localSet->index;
        localSet->makeSet();
        setScratch = localSet;
      } else {
        // In the former 2 cases, scratchType must already be nullable because
        // it's an existing local and all locals are relaxed without exception.
        // Here we introduce a new local, and (*currp)->type is not necessarily
        // nullable. Force scratchType to be nullable to match our treatment of
        // other locals.
        std::ignore = makeNullable(scratchType);
        scratch = builder.addVar(func, scratchType);

        setScratch = builder.makeLocalSet(scratch, *currp);
      }

      std::vector<Expression*> tupleArgs;
      for (size_t i = 0; i < constraints.size(); i++) {
        Expression* extract = builder.makeTupleExtract(
          builder.makeLocalGet(scratch, scratchType), i);
        if (demandsNonNull[i]) {
          insertRefAsNonNull(&extract, builder);
        }

        tupleArgs.push_back(extract);
      }

      auto* tupleMake = builder.makeTupleMake(tupleArgs);

      if (setScratch) {
        *currp = builder.makeBlock({setScratch, tupleMake});
      } else {
        *currp = tupleMake;
      }
    }

    void noteUnknown() {
      // This is an unreachable with a type immediate e.g. struct.set.
      // In this case we don't need to insert any ref.as_non_null.
    }

    Type getLabelType(Name) {
      // Labeled blocks are skipped. See `InsertRefAsNonNull::visitExpression`.
      WASM_UNREACHABLE("unexpected branch");
    }

    void visitCall(Call* curr) {
      // Super::visitCall notes any constraints for the call to
      // call.without.effects (which will often be relaxed with no
      // ref.as_non_null needed, unless its signature is public or otherwise
      // unrelaxable, e.g. shared with a tag). We also need to note constraints
      // from the underlying call target as if it were a call_ref.
      if (Intrinsics(wasm).isCallWithoutEffects(curr)) {
        if (curr->operands.back()->type.isSignature()) {
          const auto& params =
            curr->operands.back()->type.getHeapType().getSignature().params;
          assert(params.size() == curr->operands.size() - 1);
          for (size_t i = 0; i < params.size(); ++i) {
            note(&curr->operands[i], params[i]);
          }
        }
      }

      Super::visitCall(curr);
    }
  } typer;

  InsertRefAsNonNull(const PassOptions& passOptions,
                     Module& module,
                     Function* func)
    : typer(passOptions, module, func) {}

  void doWalkFunction(Function* func) {
    Super::doWalkFunction(func);

    // Handle the implicit return.
    typer.note(&func->body, func->getResults());
  }

  void visitExpression(Expression* curr) {
    // Types for labeled blocks will be handled by ReFinalize. Skip these
    // so we don't need to implement `getLabelType`.
    if (Properties::isBranch(curr) ||
        Properties::isControlFlowStructure(curr)) {
      return;
    }

    typer.visit(curr);
  }
};

// Pass implementing the bulk of function-parallel work after global rewrites
// are done.
struct LocalsToNullable : WalkerPass<PostWalker<LocalsToNullable>> {
  using Super = WalkerPass<PostWalker<LocalsToNullable>>;

  const std::unordered_set<Function*>& funcsWithRelaxedSignature;

  // true iff any expression types were changed.
  // false if only dead local definitions were changed.
  bool changed = false;

  // true iff the function's signature was relaxed before this pass ran, i.e. if
  // funcsWithRelaxedSignature contains the function.
  bool signatureWasRelaxed = false;

  LocalsToNullable(
    const std::unordered_set<Function*>& funcsWithRelaxedSignature)
    : funcsWithRelaxedSignature(funcsWithRelaxedSignature) {}

  std::unique_ptr<Pass> create() override {
    return std::make_unique<LocalsToNullable>(funcsWithRelaxedSignature);
  }

  bool isFunctionParallel() override { return true; }

  bool requiresNonNullableLocalFixups() override { return false; }

  bool runsOnFunction(Function* func) const override {
    return func->vars.size() > 0 || funcsWithRelaxedSignature.contains(func);
  }

  // 1. Make all local definitions nullable and update gets and sets.
  // 2. Refinalize to fixup block types
  // 3. Insert ref.as_non_null where a parent demands it, e.g. return values,
  //    calls to unrelaxed imports, unrelaxed struct.set.
  // 4. Refinalize to update types of blocks and other fallthrough expressions
  //    whose inner values were modified in step 3.
  void doWalkFunction(Function* func) {
    signatureWasRelaxed = funcsWithRelaxedSignature.contains(func);

    bool changedLocals = false;
    for (Index i = 0; i < func->vars.size(); ++i) {
      changedLocals |= makeNullable(func->vars[i]);
    }
    if (!changedLocals && !signatureWasRelaxed) {
      return;
    }

    Super::doWalkFunction(func);

    if (!changed && !signatureWasRelaxed) {
      return;
    }
    ReFinalize().walkFunctionInModule(func, getModule());
    InsertRefAsNonNull(getPassOptions(), *getModule(), func)
      .walkFunctionInModule(func, getModule());
    ReFinalize().walkFunctionInModule(func, getModule());
  }

  void visitLocalGet(LocalGet* curr) {
    if (!signatureWasRelaxed && getFunction()->isParam(curr->index)) {
      return;
    }

    changed |= makeNullable(curr->type);
  }

  void visitLocalSet(LocalSet* curr) {
    if (!signatureWasRelaxed && getFunction()->isParam(curr->index)) {
      return;
    }

    if (curr->isTee()) {
      changed |= makeNullable(curr->type);
    }
  }
};

struct RelaxNullability : Pass {
  bool requiresNonNullableLocalFixups() override { return false; }

  void run(Module* module) override {
    if (!module->features.hasGC()) {
      // Nothing to relax.
      return;
    }

    std::unordered_set<Function*> jsCalledFuncs;
    if (!getPassOptions().trapsNeverHappen) {
      for (Name name : Intrinsics(*module).getJSCalledFunctions()) {
        jsCalledFuncs.insert(module->getFunction(name));
      }
    }

    auto unrelaxableTypes = getUnrelaxableTypes(*module, jsCalledFuncs);

    // Rewrite signatures globally.
    auto relaxedTypes =
      relaxTypes(module, getPassOptions().worldMode, unrelaxableTypes);
    // Rewrite signatures for private functions by giving them a new private
    // type.
    auto relaxedFuncs =
      relaxFunctionParams(module, relaxedTypes, jsCalledFuncs);

    PassRunner runner(getPassRunner());
    runner.add(std::make_unique<LocalsToNullable>(relaxedFuncs));
    runner.run();
  }

private:
  // Rewrites private signature types to have nullable params and returns the
  // set of newly rewritten types.
  std::unordered_set<HeapType>
  relaxTypes(Module* module,
             WorldMode worldMode,
             const std::unordered_set<HeapType>& unrelaxableTypes) {
    class Rewriter : private GlobalTypeRewriter {
    public:
      Rewriter(Module& wasm,
               WorldMode worldMode,
               const std::unordered_set<HeapType>& unrelaxableTypes)
        : GlobalTypeRewriter(wasm, worldMode),
          unrelaxableTypes(unrelaxableTypes) {}

      // return the set of relaxed types.
      std::unordered_set<HeapType> update() {
        auto typeMap = rebuildTypes(getSortedTypes(getPrivatePredecessors()));
        mapTypes(typeMap);

        std::unordered_set<HeapType> relaxedNewTypes;

        for (HeapType relaxedOldType : relaxedOldTypes) {
          HeapType* newType = find_or_null(typeMap, relaxedOldType);
          assert(newType && "relaxedTypes only contains private types which "
                            "must be in the typeMap");

          relaxedNewTypes.insert(*newType);
        }

        return relaxedNewTypes;
      }

    private:
      std::unordered_set<HeapType> relaxedOldTypes;
      const std::unordered_set<HeapType>& unrelaxableTypes;

      void modifySignature(HeapType oldType, Signature& sig) override {
        if (unrelaxableTypes.contains(oldType)) {
          return;
        }

        std::vector<Type> relaxedParams;

        bool changed = false;
        for (Type t : sig.params) {
          changed |= makeNullable(t);
          relaxedParams.push_back(t);
        }

        if (changed) {
          relaxedOldTypes.insert(oldType);
          sig.params = getTempTupleType(std::move(relaxedParams));
        }
      }

    } rewriter(*module, worldMode, unrelaxableTypes);
    return rewriter.update();
  }

  // Relax private functions -- even if their signature is public -- by giving
  // them a new private signature. Return the set of functions that were
  // relaxed, as well as those that were relaxed by `relaxTypes` when signatures
  // were rewritten globally.
  std::unordered_set<Function*>
  relaxFunctionParams(Module* module,
                      const std::unordered_set<HeapType>& relaxedTypes,
                      const std::unordered_set<Function*>& jsCalledFuncs) {
    auto referencedFuncs = ModuleUtils::getReferencedFuncs(*module);

    std::unordered_set<Function*> relaxedFuncs;
    for (auto& func : module->functions) {
      if (relaxedTypes.contains(func->type.getHeapType())) {
        relaxedFuncs.insert(func.get());
        continue;
      }
      if (!isSignatureRewritable(func.get(), referencedFuncs, jsCalledFuncs)) {
        continue;
      }

      std::vector<Type> relaxedParams;
      bool changed = false;
      for (Type t : func->getParams()) {
        changed |= makeNullable(t);
        relaxedParams.push_back(t);
      }

      if (changed) {
        relaxedFuncs.insert(func.get());
        func->setParams(std::move(relaxedParams));
      }
    }

    return relaxedFuncs;
  }
};

} // anonymous namespace

Pass* createRelaxNullabilityPass() { return new RelaxNullability(); }

} // namespace wasm
