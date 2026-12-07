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

//
// Replace non-escaping GC allocations with local variables in a single
// function-wide analysis and rewrite.
//
// Phase 1 builds a dataflow graph over reference expressions in a function,
// collecting candidate StructNew, fixed-size ArrayNew, and ArrayNewFixed
// allocations alongside identity and cast edges, atomic cmpxchg sites, and
// escaping uses.
//
// Phase 2 solves a smallest fixed point over Flat<AllocId> origins (i.e. the
// flat lattice of all allocation sites) across all candidate allocations
// simultaneously:
//   - Top: unknown / nullable / multiple merged allocations.
//   - Val(a): definitely non-null reference to a single allocation `a`.
//   - Bot: unreachable or statically trapping cast output.
//
// Phase 3 propagates escapes over cmpxchg (expected -> replacement) edges,
// escaping uses, and identity-edge mixes (Val(a) flowing into Top).
//
// Phase 4 rewrites every non-escaping allocation and all expressions it flows
// into in a single post-order pass, followed by ReFinalize and
// TypeUpdating::handleNonDefaultableLocals.
//

#include <cstdint>
#include <limits>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "analysis/lattices/flat.h"
#include "ir/abstract.h"
#include "ir/bits.h"
#include "ir/branch-utils.h"
#include "ir/iteration.h"
#include "ir/local-graph.h"
#include "ir/type-updating.h"
#include "ir/utils.h"
#include "pass.h"
#include "support/small_vector.h"
#include "wasm-builder.h"
#include "wasm-traversal.h"
#include "wasm.h"

namespace wasm {

namespace {

// Fixed arrays larger than this are rarely profitable to expand into locals,
// and valid Wasm can ask for huge constant sizes like (array.new (i32.const
// -1)).
constexpr uint32_t MaxArraySize = 20;

// Refer to candidate allocation sites and dataflow graph nodes by dense integer
// indices rather than pointers so the fixed-point and escape passes can store
// per-node and per-allocation state in compact flat vectors.
using AllocId = uint32_t;
using NodeId = uint32_t;
constexpr NodeId TopNode = 0;

// Lattice of origins used in Phase 2 origin analysis.
using OriginLattice = analysis::Flat<AllocId>;
using Origin = OriginLattice::Element;

// Metadata and lowered local variable assignments for a candidate allocation
// (either a struct.new* or array.new*).
struct AllocInfo {
  Expression* expr = nullptr;
  FieldList fields;
  bool escaped = false;

  // Populated before Phase 4 if we can optimize this allocation.
  std::vector<Index> fieldLocals;
  std::optional<Index> descLocal;

  std::optional<HeapType> getDescHeapType() const {
    return expr->type.getHeapType().getDescriptorType();
  }

  Type getDescLocalType() const {
    auto descHeapType = getDescHeapType();
    assert(descHeapType.has_value());
    return Type(*descHeapType, NonNullable, Exact);
  }
};

// An atomic cmpxchg site linking expected and replacement origins. If the
// expected allocation does not escape, it can never reside in the heap field
// being compared, so the comparison always fails at runtime and replacement is
// never written to memory. If expected escapes, however, it could match the
// heap value at runtime and cause cmpxchg to store replacement into the heap,
// forcing replacement to escape as well.
struct CmpxchgSite {
  NodeId expNode;
  NodeId repNode;
};

// Shared per-function state populated by GraphBuilder (Phase 1) and consumed by
// origin propagation (Phase 2), escape analysis (Phase 3), and IR rewriting
// (Phase 4).
struct AnalysisState {
  // Flat lattice over AllocId values (Bot < Val(alloc) < Top).
  OriginLattice originLattice;
  // Metadata and lowered local indices for each candidate allocation, indexed
  // by AllocId.
  std::vector<AllocInfo> allocs;
  // Maps tracked reference-typed expressions to their dataflow NodeId.
  std::unordered_map<Expression*, NodeId> exprNodes;
  // Maps each NodeId back to its Expression* (nullptr for TopNode).
  std::vector<Expression*> nodeExprs;
  // Current lattice value for each dataflow node, indexed by NodeId.
  std::vector<Origin> origins;
  // Directed dataflow edges (from, to) between tracked nodes. Edges into
  // RefCast nodes trigger cast re-evaluation; all other edges propagate
  // reference values unchanged.
  std::vector<std::pair<NodeId, NodeId>> edges;
  // Nodes whose values flow into contexts that escape the function or alias
  // heap memory.
  std::vector<NodeId> escapingNodes;
  // Tracked cmpxchg sites where an escaping expected value forces replacement
  // to escape.
  std::vector<CmpxchgSite> cmpxchgSites;

  AnalysisState() {
    // Node 0 (TopNode) is a shared sentinel node with fixed origin Top
    // representing expressions absent from exprNodes that can never produce a
    // candidate allocation (e.g. call, global.get, struct.get, or ref.null).
    origins.push_back(originLattice.getTop());
    nodeExprs.push_back(nullptr);
  }

  NodeId getNode(Expression* curr) {
    assert(curr);
    assert(curr->type.isRef());
    auto [it, inserted] = exprNodes.emplace(curr, NodeId(origins.size()));
    if (inserted) {
      origins.push_back(originLattice.getBottom());
      nodeExprs.push_back(curr);
    }
    return it->second;
  }

  NodeId getNodeOrTop(Expression* curr) const {
    assert(curr);
    assert(curr->type.isRef());
    auto it = exprNodes.find(curr);
    return it != exprNodes.end() ? it->second : TopNode;
  }

  const Origin& getOrigin(Expression* curr) const {
    return origins[getNodeOrTop(curr)];
  }

  void join(Expression* curr, Origin val) {
    originLattice.join(origins[getNode(curr)], val);
  }

  void joinTop(Expression* curr) { join(curr, originLattice.getTop()); }

  void addEdge(NodeId fromNode, NodeId toNode) {
    if (fromNode == TopNode) {
      originLattice.join(origins[toNode], originLattice.getTop());
    } else {
      edges.emplace_back(fromNode, toNode);
    }
  }

  void addEdge(Expression* from, NodeId toNode) {
    // Since we are building up the graph via a post-order traversal, we will
    // have visited a child node (i.e. `from`) before its parent (i.e.
    // `toNode`). If the child is not already in the graph, then it must be
    // something we can't analyze, so we represent it as Top.
    addEdge(getNodeOrTop(from), toNode);
  }

  void addEdge(NodeId fromNode, Expression* to) {
    addEdge(fromNode, getNode(to));
  }

  void addEdge(Expression* from, Expression* to) {
    addEdge(getNodeOrTop(from), getNode(to));
  }

  void escapeIfRef(Expression* curr) {
    if (curr->type.isRef()) {
      NodeId node = getNodeOrTop(curr);
      if (node != TopNode) {
        escapingNodes.push_back(node);
      }
    }
  }
};

// Phase 1: Single post-order walk over the function body to collect candidate
// allocations, dataflow edges, cmpxchg sites, and escaping uses.
struct GraphBuilder
  : public ControlFlowWalker<GraphBuilder,
                             UnifiedExpressionVisitor<GraphBuilder>> {
  AnalysisState& state;
  Function* func;
  Module& wasm;
  // Reference-typed local.gets collected during the walk to connect to their
  // reaching local.sets in build().
  std::vector<LocalGet*> refLocalGets;

  GraphBuilder(AnalysisState& state, Function* func, Module& wasm)
    : state(state), func(func), wasm(wasm) {}

  void build() {
    walk(func->body);

    if (state.allocs.empty()) {
      // Nothing to optimize.
      return;
    }

    // Values returned out of the function body escape.
    state.escapeIfRef(func->body);

    // Connect local.gets to reaching local.sets via LazyLocalGraph.
    LazyLocalGraph localGraph(func, &wasm);
    for (auto* get : refLocalGets) {
      for (LocalSet* set : localGraph.getSets(get)) {
        if (!set) {
          // Reading entry/default local value violates the single-live-instance
          // invariant (e.g. a value from an earlier loop iteration or param).
          state.joinTop(get);
        } else {
          assert(set->value->type.isRef() && "unexpected unreachable set");
          state.addEdge(set->value, get);
        }
      }
    }
  }

  void visitExpression(Expression* curr) {
    // Default to assuming all reference-typed children escape.
    for (auto* child : ChildIterator(curr)) {
      state.escapeIfRef(child);
    }
    // Unhandled scope-branching instructions (e.g. TryTable, BrOn) can send
    // values to enclosing ref-typed Blocks. Initialize those target Blocks with
    // Top so any candidate allocations flowing into them are treated as
    // escaping.
    // TODO: Model BrOn* and TryTable dataflow edges directly instead of
    // conservatively initializing target blocks with Top.
    BranchUtils::operateOnScopeNameUsesAndSentTypes(
      curr, [&](Name& name, Type sentType) {
        if (sentType.isRef()) {
          auto* target = findBreakTarget(name);
          assert(target);
          assert(target->type.isRef());
          state.joinTop(target);
        }
      });
  }

  AllocId addCandidateAlloc(Expression* curr, const FieldList& fields) {
    assert(state.allocs.size() < std::numeric_limits<AllocId>::max());
    auto id = AllocId(state.allocs.size());
    auto& info = state.allocs.emplace_back();
    info.expr = curr;
    info.fields.assign(fields.begin(), fields.end());
    state.join(curr, state.originLattice.get(id));
    return id;
  }

  void visitStructNew(StructNew* curr) {
    // TODO: Track field, element, and descriptor edges to optimize nested
    // allocations.
    for (auto* op : curr->operands) {
      state.escapeIfRef(op);
    }
    if (curr->desc) {
      state.escapeIfRef(curr->desc);
    }
    // We still visit and escape operands above even when curr is unreachable,
    // because a later unreachable operand lets earlier operands execute before
    // trapping. Only register reachable struct.new instructions as candidates.
    if (curr->type != Type::unreachable) {
      assert(!curr->desc || curr->desc->type.isRef());
      addCandidateAlloc(curr, curr->type.getHeapType().getStruct().fields);
    }
  }

  void visitArrayNew(ArrayNew* curr) {
    // Escape init even if curr is unreachable (init executes before a trap in
    // size).
    if (curr->init) {
      state.escapeIfRef(curr->init);
    }
    if (curr->type != Type::unreachable) {
      if (auto* c = curr->size->dynCast<Const>()) {
        uint32_t size = c->value.getUnsigned();
        if (size < MaxArraySize) {
          FieldList fields(size, curr->type.getHeapType().getArray().element);
          addCandidateAlloc(curr, fields);
        }
      }
    }
  }

  void visitArrayNewFixed(ArrayNewFixed* curr) {
    // Escape element operands even if curr is unreachable (earlier operands
    // execute before an unreachable operand traps).
    for (auto* val : curr->values) {
      state.escapeIfRef(val);
    }
    if (curr->type != Type::unreachable) {
      if (curr->values.size() < MaxArraySize) {
        FieldList fields(curr->values.size(),
                         curr->type.getHeapType().getArray().element);
        addCandidateAlloc(curr, fields);
      }
    }
  }

  // Block and Loop fallthroughs are wired directly rather than via
  // Properties::getImmediateFallthrough, which conservatively rejects all named
  // blocks and loops.
  void visitBlock(Block* curr) {
    if (curr->type.isRef()) {
      assert(!curr->list.empty());
      if (curr->list.back()->type.isRef()) {
        state.addEdge(curr->list.back(), curr);
      }
    }
  }

  void visitLoop(Loop* curr) {
    if (curr->type.isRef()) {
      if (curr->body->type.isRef()) {
        state.addEdge(curr->body, curr);
      }
    }
  }

  void visitIf(If* curr) {
    if (curr->type.isRef()) {
      assert(curr->ifFalse);
      NodeId outNode = state.getNode(curr);
      if (curr->ifTrue->type.isRef()) {
        state.addEdge(curr->ifTrue, outNode);
      }
      if (curr->ifFalse->type.isRef()) {
        state.addEdge(curr->ifFalse, outNode);
      }
    }
  }

  void visitSelect(Select* curr) {
    if (curr->type.isRef()) {
      assert(curr->ifTrue->type.isRef());
      assert(curr->ifFalse->type.isRef());
      NodeId outNode = state.getNode(curr);
      state.addEdge(curr->ifTrue, outNode);
      state.addEdge(curr->ifFalse, outNode);
    }
  }

  void visitBreak(Break* curr) {
    if (curr->value && curr->value->type.isRef()) {
      auto* target = findBreakTarget(curr->name);
      assert(target);
      assert(target->type.isRef());
      NodeId valNode = state.getNodeOrTop(curr->value);
      state.addEdge(valNode, target);
      // Reachable ref-typed br_if also returns its value (unconditional br has
      // unreachable type).
      if (curr->type.isRef()) {
        state.addEdge(valNode, curr);
      }
    }
  }

  void visitSwitch(Switch* curr) {
    if (curr->value && curr->value->type.isRef()) {
      NodeId valNode = state.getNodeOrTop(curr->value);
      for (Name name : BranchUtils::getUniqueTargets(curr)) {
        auto* target = findBreakTarget(name);
        assert(target);
        assert(target->type.isRef());
        state.addEdge(valNode, target);
      }
    }
  }

  void visitLocalSet(LocalSet* curr) {
    // In Binaryen IR, a local.tee is a LocalSet whose expression type is
    // the local's type rather than Type::none. Its write to the local is
    // wired to reaching local.gets via LazyLocalGraph in build(), while its
    // fallthrough value flows to its parent expression via this identity
    // edge.
    if (curr->isTee() && curr->value->type.isRef()) {
      state.addEdge(curr->value, curr);
    }
  }

  void visitLocalGet(LocalGet* curr) {
    if (curr->type.isRef()) {
      refLocalGets.push_back(curr);
      state.getNode(curr);
    }
  }

  void visitRefAs(RefAs* curr) {
    if (curr->op == RefAsNonNull) {
      if (curr->type.isRef()) {
        assert(curr->value->type.isRef());
        state.addEdge(curr->value, curr);
      }
    } else {
      visitExpression(curr);
    }
  }

  void visitRefCast(RefCast* curr) {
    // Neither ref nor desc escapes through ref.cast{,_desc_eq}; if the cast
    // is already unreachable, Optimizer will skip it.
    if (curr->type.isRef()) {
      assert(curr->ref->type.isRef());
      NodeId refNode = state.getNodeOrTop(curr->ref);
      if (refNode == TopNode) {
        // We already know this cast is not optimizable, so we don't need to
        // consider it further.
        return;
      }
      NodeId outNode = state.getNode(curr);
      state.addEdge(refNode, outNode);
      if (curr->desc) {
        assert(curr->desc->type.isRef());
        NodeId descNode = state.getNodeOrTop(curr->desc);
        if (descNode != TopNode) {
          // Only add edges from tracked descriptors; a Top descriptor must
          // not join Top into outNode because the cast result originates from
          // ref.
          state.addEdge(descNode, outNode);
        }
      }
    }
  }

  // These instructions only inspect or consume their reference operands without
  // letting them escape; overriding them prevents visitExpression from marking
  // their reference children as escaping.
  void visitDrop(Drop* curr) {}
  void visitRefIsNull(RefIsNull* curr) {}
  void visitRefEq(RefEq* curr) {}
  void visitRefTest(RefTest* curr) {}
  void visitRefGetDesc(RefGetDesc* curr) {}
  void visitStructGet(StructGet* curr) {}

  void visitStructSet(StructSet* curr) { state.escapeIfRef(curr->value); }

  void visitStructRMW(StructRMW* curr) { state.escapeIfRef(curr->value); }

  void handleCmpxchg(Expression* cmpxchg,
                     Expression* expected,
                     Expression* replacement) {
    if (!replacement->type.isRef()) {
      return;
    }
    NodeId repNode = state.getNodeOrTop(replacement);
    if (repNode == TopNode) {
      // We will not optimize replacement anyway, so it doesn't depend on
      // whether expected escapes.
      return;
    }
    if (cmpxchg->type == Type::unreachable || !expected->type.isRef()) {
      // Optimizer leaves unreachable cmpxchg operations in place. If a
      // reachable `ref` requires `replacement` to be non-nullable, or a bottom
      // nullref cmpxchg takes its non-nullable result type from
      // `replacement->type` in `finalize()`, optimizing `replacement` and
      // replacing it with a null would cause a validation failure. Escape
      // `replacement` to avoid this.
      state.escapingNodes.push_back(repNode);
      return;
    }
    NodeId expNode = state.getNodeOrTop(expected);
    if (expNode == TopNode) {
      state.escapingNodes.push_back(repNode);
    } else {
      state.cmpxchgSites.push_back({expNode, repNode});
    }
  }

  void visitStructCmpxchg(StructCmpxchg* curr) {
    handleCmpxchg(curr, curr->expected, curr->replacement);
  }

  void visitArrayGet(ArrayGet* curr) {
    if (!curr->index->is<Const>()) {
      state.escapeIfRef(curr->ref);
    }
  }

  void visitArraySet(ArraySet* curr) {
    if (!curr->index->is<Const>()) {
      state.escapeIfRef(curr->ref);
    }
    state.escapeIfRef(curr->value);
  }

  void visitArrayRMW(ArrayRMW* curr) {
    if (!curr->index->is<Const>()) {
      state.escapeIfRef(curr->ref);
    }
    state.escapeIfRef(curr->value);
  }

  void visitArrayCmpxchg(ArrayCmpxchg* curr) {
    if (!curr->index->is<Const>()) {
      state.escapeIfRef(curr->ref);
    }
    // Note: expected never escapes even when index is non-constant.
    handleCmpxchg(curr, curr->expected, curr->replacement);
  }
};

// Phase 2: Solve smallest fixed point over Flat<AllocId> origins to find which
// allocation each Expression's value comes from (possibly none or many).
void computeOrigins(AnalysisState& state) {
  size_t numNodes = state.origins.size();
  // Build a compressed-sparse-row (CSR) forward-adjacency table from
  // state.edges: first count outgoing edges per node and compute prefix sums in
  // outOffsets so node u's targets live in [outOffsets[u], outOffsets[u + 1]).
  std::vector<NodeId> outOffsets(numNodes + 1, 0);
  for (const auto& [u, v] : state.edges) {
    ++outOffsets[u + 1];
  }
  for (size_t u = 0; u < numNodes; ++u) {
    outOffsets[u + 1] += outOffsets[u];
  }
  // Populate each source node's slice in outTargets. nextTargetIdx[u] starts
  // at outOffsets[u] and advances as targets of u are written, tracking the
  // next slot to fill (i.e. outOffsets[u] plus the number of targets populated
  // for u so far).
  std::vector<NodeId> outTargets(state.edges.size());
  std::vector<NodeId> nextTargetIdx(outOffsets.begin(),
                                    outOffsets.begin() + numNodes);
  for (const auto& [u, v] : state.edges) {
    outTargets[nextTargetIdx[u]++] = v;
  }

  // Skip sink nodes that have no outgoing edges to propagate into.
  std::vector<bool> inWorklist(numNodes, false);
  std::vector<NodeId> worklist;
  auto pushNode = [&](NodeId u) {
    if (outOffsets[u] != outOffsets[u + 1]) {
      if (!inWorklist[u]) {
        inWorklist[u] = true;
        worklist.push_back(u);
      }
    }
  };

  // Start at node 1 because TopNode (0) never has outgoing edges.
  for (NodeId u = 1; u < numNodes; ++u) {
    if (!state.origins[u].isBottom()) {
      pushNode(u);
    }
  }

  while (!worklist.empty()) {
    NodeId u = worklist.back();
    worklist.pop_back();
    inWorklist[u] = false;

    Origin uOrigin = state.origins[u];
    for (NodeId i = outOffsets[u], end = outOffsets[u + 1]; i < end; ++i) {
      NodeId v = outTargets[i];
      Origin out = uOrigin;
      if (auto* cast = state.nodeExprs[v]->dynCast<RefCast>()) {
        // The cast flows through the reference value, unless we know it will
        // fail, in which case we don't need to update the output at all.
        out = state.getOrigin(cast->ref);
        // Check failure due to missing descriptor.
        // TODO: Consider the specific descriptor allocation once we can do
        // better than always considering it to have escaped.
        if (cast->desc && state.getOrigin(cast->desc).isBottom()) {
          continue;
        }
        // Check failure due to type mismatch.
        if (const auto* alloc = out.getVal()) {
          if (!Type::isSubType(state.allocs[*alloc].expr->type, cast->type)) {
            continue;
          }
        }
      }
      if (state.originLattice.join(state.origins[v], out)) {
        pushNode(v);
      }
    }
  }
}

// Phase 3: Compute escaped allocations and return whether any remain unescaped
// and can be optimized. Return true if we find something to optimize.
bool computeEscapes(AnalysisState& state) {
  size_t numAllocs = state.allocs.size();
  // Conditional escape adjacency list: escapeAdj[u] lists replacement
  // allocations v that must escape if expected allocation u escapes in a
  // cmpxchg. Lazily allocated since candidate-to-candidate cmpxchg is rare.
  std::vector<SmallVector<AllocId, 1>> escapeAdj;
  std::vector<AllocId> worklist;

  auto addEscapeEdge = [&](AllocId from, AllocId to) {
    if (escapeAdj.empty()) {
      escapeAdj.resize(numAllocs);
    }
    escapeAdj[from].push_back(to);
  };

  auto markEscaped = [&](AllocId alloc) {
    if (!state.allocs[alloc].escaped) {
      state.allocs[alloc].escaped = true;
      worklist.push_back(alloc);
    }
  };

  for (const auto& site : state.cmpxchgSites) {
    const auto* repAlloc = state.origins[site.repNode].getVal();
    if (!repAlloc) {
      // Replacement is either unreachable (Bot) or already mixed to Top (whose
      // incoming allocations escape via the mixing check below).
      continue;
    }
    const auto& expOrigin = state.origins[site.expNode];
    if (expOrigin.isTop()) {
      // Expected may be an arbitrary heap reference that matches the stored
      // value at runtime, so replacement may be written to the heap.
      markEscaped(*repAlloc);
    } else if (const auto* expAlloc = expOrigin.getVal()) {
      // If expAlloc ends up escaping, expected remains a live heap reference
      // that could match the field at runtime and cause cmpxchg to write
      // replacement to the heap, so repAlloc must escape too (when
      // *expAlloc == *repAlloc, that is already vacuously true without another
      // edge in the graph).
      if (*expAlloc != *repAlloc) {
        addEscapeEdge(*expAlloc, *repAlloc);
      }
    } else {
      // The cmpxchg is never executed, so it cannot cause the replacement to
      // escape.
      assert(expOrigin.isBottom());
    }
  }

  for (NodeId u : state.escapingNodes) {
    if (const auto* alloc = state.origins[u].getVal()) {
      markEscaped(*alloc);
    }
  }

  // Mixing check: if an allocation flows into an identity edge whose target
  // became Top (e.g. mixed with null or another allocation), mark it escaped.
  // Edges into RefCast nodes are excluded because a descriptor operand does not
  // flow to the cast's output, so RefCast can never cause mixing.
  for (const auto& [u, v] : state.edges) {
    if (state.nodeExprs[v]->is<RefCast>()) {
      continue;
    }
    if (const auto* alloc = state.origins[u].getVal()) {
      if (state.origins[v].isTop()) {
        markEscaped(*alloc);
      }
    }
  }

  if (!escapeAdj.empty()) {
    while (!worklist.empty()) {
      AllocId alloc = worklist.back();
      worklist.pop_back();
      for (AllocId dep : escapeAdj[alloc]) {
        markEscaped(dep);
      }
    }
  }

  for (const auto& info : state.allocs) {
    if (!info.escaped) {
      return true;
    }
  }
  return false;
}

// Phase 4: Rewrite all non-escaping allocations and their uses in one
// post-order walk.
struct Optimizer : public PostWalker<Optimizer> {
  AnalysisState& state;
  Function* func;
  Module& wasm;
  Builder builder;

  Optimizer(AnalysisState& state, Function* func, Module& wasm)
    : state(state), func(func), wasm(wasm), builder(wasm) {}

  void optimize() {
    for (auto& info : state.allocs) {
      if (info.escaped) {
        continue;
      }
      // We will optimize this allocation. Create locals for its fields and
      // descriptor.
      info.fieldLocals.reserve(info.fields.size());
      for (const auto& field : info.fields) {
        info.fieldLocals.push_back(builder.addVar(func, field.type));
      }
      if (info.getDescHeapType()) {
        info.descLocal = builder.addVar(func, info.getDescLocalType());
      }
    }

    walk(func->body);

    ReFinalize().walkFunctionInModule(func, &wasm);
    TypeUpdating::handleNonDefaultableLocals(func, wasm);
  }

  Expression* replaceCurrent(Expression* rep) {
    // Preserve the old expression's dataflow node on its replacement so
    // ancestor visitors later in the post-order walk still see the same origin
    // for values flowing out of rewritten subexpressions.
    if (auto it = state.exprNodes.find(getCurrent());
        it != state.exprNodes.end()) {
      NodeId node = it->second;
      state.exprNodes[rep] = node;
    }
    return PostWalker<Optimizer>::replaceCurrent(rep);
  }

  // If `curr` evaluates exclusively to a single non-escaping candidate
  // allocation, return its ID; otherwise return nullopt.
  std::optional<AllocId> getOptimizedAlloc(Expression* curr) {
    auto it = state.exprNodes.find(curr);
    if (it == state.exprNodes.end()) {
      return std::nullopt;
    }
    if (const auto* alloc = state.origins[it->second].getVal()) {
      if (!state.allocs[*alloc].escaped) {
        return *alloc;
      }
    }
    return std::nullopt;
  }

  // Returns true when `curr` could match an existing heap value at runtime
  // (i.e. it is neither a non-escaping allocation nor dynamically
  // unreachable).
  bool canMatchHeapValue(Expression* curr) {
    if (getOptimizedAlloc(curr)) {
      return false;
    }
    auto it = state.exprNodes.find(curr);
    return it == state.exprNodes.end() || !state.origins[it->second].isBottom();
  }

  // Create the null value with which we will replace an optimized allocation.
  Expression* makeOptimizedNull(AllocId alloc) {
    return builder.makeRefNull(
      state.allocs[alloc].expr->type.getHeapType().getBottom());
  }

  void visitLocalSet(LocalSet* curr) {
    if (getOptimizedAlloc(curr->value)) {
      if (curr->isTee()) {
        replaceCurrent(curr->value);
      } else {
        assert(curr->type == Type::none);
        replaceCurrent(builder.makeDrop(curr->value));
      }
    }
  }

  void visitLocalGet(LocalGet* curr) {
    if (auto alloc = getOptimizedAlloc(curr)) {
      assert(curr->type != Type::unreachable);
      replaceCurrent(makeOptimizedNull(*alloc));
    }
  }

  void visitStructNew(StructNew* curr) {
    auto alloc = getOptimizedAlloc(curr);
    if (!alloc) {
      return;
    }
    const auto& info = state.allocs[*alloc];
    assert(info.expr == curr);
    SmallVector<Expression*, 8> contents;
    SmallVector<Index, 8> tempIndexes;

    // Evaluate all operands and the descriptor into fresh temporary locals
    // before writing the allocation's field/descriptor locals, so earlier
    // reads or traps in later operands (e.g. inside a loop iteration) observe
    // the previous instance's state intact.
    if (!curr->isWithDefault()) {
      tempIndexes.reserve(info.fields.size());
      for (Index i = 0; i < info.fields.size(); ++i) {
        Index temp = builder.addVar(func, info.fields[i].type);
        tempIndexes.push_back(temp);
        contents.push_back(builder.makeLocalSet(temp, curr->operands[i]));
      }
    }
    std::optional<Index> tempDesc;
    if (curr->desc) {
      Type descLocalType = info.getDescLocalType();
      tempDesc = builder.addVar(func, descLocalType);
      Expression* desc = curr->desc;
      if (desc->type.isNullableRef()) {
        desc = builder.makeRefAs(RefAsNonNull, desc);
      }
      contents.push_back(builder.makeLocalSet(*tempDesc, desc));
    }

    for (Index i = 0; i < info.fields.size(); ++i) {
      Expression* val =
        curr->isWithDefault()
          ? builder.makeConstantExpression(
              Literal::makeZero(info.fields[i].type))
          : builder.makeLocalGet(tempIndexes[i], info.fields[i].type);
      contents.push_back(builder.makeLocalSet(info.fieldLocals[i], val));
    }
    if (curr->desc) {
      contents.push_back(builder.makeLocalSet(
        *info.descLocal,
        builder.makeLocalGet(*tempDesc, info.getDescLocalType())));
    }
    contents.push_back(makeOptimizedNull(*alloc));
    replaceCurrent(builder.makeBlock(contents));
  }

  void visitArrayNew(ArrayNew* curr) {
    auto alloc = getOptimizedAlloc(curr);
    if (!alloc) {
      return;
    }
    const auto& info = state.allocs[*alloc];
    assert(info.expr == curr);
    Type elemType = curr->type.getHeapType().getArray().element.type;

    if (curr->isWithDefault()) {
      SmallVector<Expression*, 8> contents;
      for (Index local : info.fieldLocals) {
        contents.push_back(builder.makeLocalSet(
          local, builder.makeConstantExpression(Literal::makeZero(elemType))));
      }
      contents.push_back(makeOptimizedNull(*alloc));
      replaceCurrent(builder.makeBlock(contents));
      return;
    }

    if (info.fields.empty()) {
      replaceCurrent(builder.makeSequence(builder.makeDrop(curr->init),
                                          makeOptimizedNull(*alloc)));
      return;
    }

    // Store curr->init into a temp once so it executes once and before any
    // element local is overwritten.
    Index initTemp = builder.addVar(func, elemType);
    SmallVector<Expression*, 8> contents;
    contents.push_back(builder.makeLocalSet(initTemp, curr->init));
    for (Index local : info.fieldLocals) {
      contents.push_back(
        builder.makeLocalSet(local, builder.makeLocalGet(initTemp, elemType)));
    }
    contents.push_back(makeOptimizedNull(*alloc));
    replaceCurrent(builder.makeBlock(contents));
  }

  void visitArrayNewFixed(ArrayNewFixed* curr) {
    auto alloc = getOptimizedAlloc(curr);
    if (!alloc) {
      return;
    }
    const auto& info = state.allocs[*alloc];
    assert(info.expr == curr);
    Type elemType = curr->type.getHeapType().getArray().element.type;
    SmallVector<Index, 8> tempIndexes;
    SmallVector<Expression*, 8> contents;
    tempIndexes.reserve(info.fields.size());

    // Evaluate all element operands into temps before overwriting element
    // locals so earlier values remain intact if a later operand traps or reads
    // them.
    for (Index i = 0; i < info.fields.size(); ++i) {
      Index temp = builder.addVar(func, elemType);
      tempIndexes.push_back(temp);
      contents.push_back(builder.makeLocalSet(temp, curr->values[i]));
    }
    for (Index i = 0; i < info.fields.size(); ++i) {
      contents.push_back(builder.makeLocalSet(
        info.fieldLocals[i], builder.makeLocalGet(tempIndexes[i], elemType)));
    }
    contents.push_back(makeOptimizedNull(*alloc));
    replaceCurrent(builder.makeBlock(contents));
  }

  void visitRefAs(RefAs* curr) {
    if (curr->op == RefAsNonNull && getOptimizedAlloc(curr->value)) {
      assert(curr->type != Type::unreachable);
      replaceCurrent(curr->value);
    }
  }

  void visitRefIsNull(RefIsNull* curr) {
    if (getOptimizedAlloc(curr->value)) {
      assert(curr->type != Type::unreachable);
      replaceCurrent(builder.makeSequence(builder.makeDrop(curr->value),
                                          builder.makeConst(int32_t(0))));
    }
  }

  void visitRefEq(RefEq* curr) {
    if (curr->type == Type::unreachable) {
      return;
    }
    auto lhsAlloc = getOptimizedAlloc(curr->left);
    auto rhsAlloc = getOptimizedAlloc(curr->right);
    if (lhsAlloc || rhsAlloc) {
      bool same = lhsAlloc && rhsAlloc && *lhsAlloc == *rhsAlloc;
      replaceCurrent(builder.makeBlock({builder.makeDrop(curr->left),
                                        builder.makeDrop(curr->right),
                                        builder.makeConst(int32_t(same))}));
    }
  }

  void visitRefTest(RefTest* curr) {
    if (auto alloc = getOptimizedAlloc(curr->ref)) {
      assert(curr->type != Type::unreachable);
      int32_t res =
        Type::isSubType(state.allocs[*alloc].expr->type, curr->castType);
      replaceCurrent(builder.makeSequence(builder.makeDrop(curr->ref),
                                          builder.makeConst(res)));
    }
  }

  void visitRefCast(RefCast* curr) {
    if (curr->type == Type::unreachable) {
      return;
    }
    auto refAlloc = getOptimizedAlloc(curr->ref);
    auto descAlloc = curr->desc ? getOptimizedAlloc(curr->desc) : std::nullopt;
    if (!refAlloc && !descAlloc) {
      return;
    }

    auto descTrap = [&]() {
      assert(curr->desc);
      replaceCurrent(builder.makeBlock({builder.makeDrop(curr->ref),
                                        builder.makeDrop(curr->desc),
                                        builder.makeUnreachable()}));
    };

    if (refAlloc && descAlloc) {
      // An allocation's descriptor is currently always marked as escaping, so a
      // non-escaping `desc` cannot match `ref`'s descriptor, and `ref` is
      // non-null, so the cast always traps.
      descTrap();
      return;
    }

    if (refAlloc) {
      const auto& info = state.allocs[*refAlloc];
      if (!curr->desc) {
        // Without a descriptor operand, the cast depends only on the static
        // type of the non-null allocation. Drop `curr->ref` and emit the null
        // placeholder directly so the cast result stays nullref even if
        // `curr->ref` merges an unoptimized Bot path with a wider supertype or
        // inexact type.
        Expression* result = Type::isSubType(info.expr->type, curr->type)
                               ? makeOptimizedNull(*refAlloc)
                               : builder.makeUnreachable();
        replaceCurrent(
          builder.makeSequence(builder.makeDrop(curr->ref), result));
        return;
      }
      // `ref` is an optimized allocation while `desc` is not optimized. If
      // origin propagation left the cast output Bot (either because the target
      // type is incompatible or `desc` never produces a value), fold to a trap;
      // otherwise check `desc` against the allocation's stored descriptor local
      // at runtime.
      auto outIt = state.exprNodes.find(curr);
      assert(outIt != state.exprNodes.end());
      if (state.origins[outIt->second].isBottom()) {
        descTrap();
        return;
      }
      assert(Type::isSubType(info.expr->type, curr->type));
      assert(info.getDescHeapType().has_value());
      replaceCurrent(builder.makeSequence(
        builder.makeDrop(curr->ref),
        builder.makeIf(
          builder.makeRefEq(
            curr->desc,
            builder.makeLocalGet(*info.descLocal, info.getDescLocalType())),
          makeOptimizedNull(*refAlloc),
          builder.makeUnreachable())));
      return;
    }

    assert(descAlloc);
    // `desc` is an optimized non-escaping allocation and `ref` is not
    // optimized, so no non-null `ref` can have `desc` as its descriptor. A
    // nullable cast can still succeed if `ref` is null, unless `curr->ref` was
    // already rewritten to unreachable earlier in the post-order walk (before
    // ReFinalize updates `curr->type`).
    if (curr->type.isNullableRef() && curr->ref->type != Type::unreachable) {
      // Stash `ref` in a scratch local before evaluating `desc` to preserve
      // operand evaluation order while keeping only a null check on `ref`.
      Type refType = curr->ref->type;
      Index scratch = builder.addVar(func, refType);
      replaceCurrent(
        builder.makeBlock({builder.makeLocalSet(scratch, curr->ref),
                           builder.makeDrop(curr->desc),
                           curr}));
      curr->desc = nullptr;
      curr->type = curr->type.with(curr->type.getHeapType().getBottom());
      curr->ref = builder.makeLocalGet(scratch, refType);
      return;
    }
    descTrap();
  }

  void visitRefGetDesc(RefGetDesc* curr) {
    if (auto alloc = getOptimizedAlloc(curr->ref)) {
      const auto& info = state.allocs[*alloc];
      assert(curr->type != Type::unreachable);
      assert(info.descLocal.has_value());
      replaceCurrent(builder.makeSequence(
        builder.makeDrop(curr->ref),
        builder.makeLocalGet(*info.descLocal, info.getDescLocalType())));
    }
  }

  void visitStructGet(StructGet* curr) {
    if (auto alloc = getOptimizedAlloc(curr->ref)) {
      assert(curr->type != Type::unreachable);
      const auto& info = state.allocs[*alloc];
      const auto& field = info.fields[curr->index];
      Expression* value =
        builder.makeLocalGet(info.fieldLocals[curr->index], field.type);
      value = Bits::makePackedFieldGet(value, field, curr->signed_, wasm);
      replaceCurrent(builder.makeSequence(builder.makeDrop(curr->ref), value));
    }
  }

  void visitStructSet(StructSet* curr) {
    if (auto alloc = getOptimizedAlloc(curr->ref)) {
      replaceCurrent(builder.makeSequence(
        builder.makeDrop(curr->ref),
        builder.makeLocalSet(state.allocs[*alloc].fieldLocals[curr->index],
                             curr->value)));
    }
  }

  void emitRMW(Expression* ref,
               Expression* value,
               AtomicRMWOp op,
               Index local,
               Type type) {
    // Capture `value` and the old field value in scratch locals to preserve
    // operand evaluation order and return the pre-RMW value.
    Index oldScratch = builder.addVar(func, type);
    Index valScratch = builder.addVar(func, type);
    Abstract::Op binop = Abstract::Add;
    Expression* newVal = nullptr;

    switch (op) {
      case RMWAdd:
        binop = Abstract::Add;
        break;
      case RMWSub:
        binop = Abstract::Sub;
        break;
      case RMWAnd:
        binop = Abstract::And;
        break;
      case RMWOr:
        binop = Abstract::Or;
        break;
      case RMWXor:
        binop = Abstract::Xor;
        break;
      case RMWXchg:
        newVal = builder.makeLocalGet(valScratch, type);
        break;
      default:
        WASM_UNREACHABLE("unexpected rmw op");
    }
    if (!newVal) {
      newVal = builder.makeBinary(Abstract::getBinary(type, binop),
                                  builder.makeLocalGet(local, type),
                                  builder.makeLocalGet(valScratch, type));
    }

    replaceCurrent(builder.makeBlock(
      {builder.makeDrop(ref),
       builder.makeLocalSet(valScratch, value),
       builder.makeLocalSet(oldScratch, builder.makeLocalGet(local, type)),
       builder.makeLocalSet(local, newVal),
       builder.makeLocalGet(oldScratch, type)}));
  }

  void visitStructRMW(StructRMW* curr) {
    if (curr->type == Type::unreachable) {
      return;
    }
    if (auto alloc = getOptimizedAlloc(curr->ref)) {
      const auto& info = state.allocs[*alloc];
      [[maybe_unused]] const auto& field = info.fields[curr->index];
      assert(!field.isPacked());
      emitRMW(curr->ref,
              curr->value,
              curr->op,
              info.fieldLocals[curr->index],
              field.type);
    }
  }

  void emitOptimizedRefCmpxchg(Expression* ref,
                               Expression* expected,
                               Expression* replacement,
                               bool expCanMatch,
                               const AllocInfo& info,
                               Index index) {
    assert(!info.fields[index].isPacked());
    Index fieldLocal = info.fieldLocals[index];
    Type fieldType = info.fields[index].type;
    if (!expCanMatch) {
      // `expected` is non-escaping or dynamically unreachable, so the
      // comparison never succeeds.
      replaceCurrent(
        builder.makeBlock({builder.makeDrop(ref),
                           builder.makeDrop(expected),
                           builder.makeDrop(replacement),
                           builder.makeLocalGet(fieldLocal, fieldType)}));
      return;
    }

    Type expectedType = fieldType;
    if (fieldType.isRef()) {
      expectedType = Type(
        HeapTypes::eq.getBasic(fieldType.getHeapType().getShared()), Nullable);
    }
    // Stash `expected`, `replacement`, and the pre-cmpxchg field value in
    // scratch locals so operand evaluation order is preserved if `replacement`
    // traps or reads/mutates `local`.
    Index oldScratch = builder.addVar(func, fieldType);
    Index expectedScratch = builder.addVar(func, expectedType);
    Index replacementScratch = builder.addVar(func, fieldType);

    Expression* pred = nullptr;
    if (fieldType.isRef()) {
      pred =
        builder.makeRefEq(builder.makeLocalGet(fieldLocal, fieldType),
                          builder.makeLocalGet(expectedScratch, expectedType));
    } else {
      pred =
        builder.makeBinary(Abstract::getBinary(fieldType, Abstract::Eq),
                           builder.makeLocalGet(fieldLocal, fieldType),
                           builder.makeLocalGet(expectedScratch, expectedType));
    }

    replaceCurrent(builder.makeBlock(
      {builder.makeDrop(ref),
       builder.makeLocalSet(expectedScratch, expected),
       builder.makeLocalSet(replacementScratch, replacement),
       builder.makeLocalSet(oldScratch,
                            builder.makeLocalGet(fieldLocal, fieldType)),
       builder.makeIf(
         pred,
         builder.makeLocalSet(
           fieldLocal, builder.makeLocalGet(replacementScratch, fieldType))),
       builder.makeLocalGet(oldScratch, fieldType)}));
  }

  void visitStructCmpxchg(StructCmpxchg* curr) {
    if (curr->type == Type::unreachable ||
        curr->ref->type == Type::unreachable) {
      return;
    }
    auto refAlloc = getOptimizedAlloc(curr->ref);
    bool expCanMatch = canMatchHeapValue(curr->expected);
    if (refAlloc) {
      emitOptimizedRefCmpxchg(curr->ref,
                              curr->expected,
                              curr->replacement,
                              expCanMatch,
                              state.allocs[*refAlloc],
                              curr->index);
      return;
    }
    if (expCanMatch) {
      return;
    }
    // `curr->ref` is unoptimized while `curr->expected` is a non-escaping
    // allocation or dynamically unreachable, so `expected` cannot match the
    // heap struct field. Stash `ref` in a scratch local before dropping
    // `expected` and `replacement` to preserve evaluation order
    // (`ChildLocalizer` cannot be used here because compound `expected` or
    // `replacement` operands whose inner allocations became `nullref` still
    // carry stale non-nullable types until `ReFinalize`, which would give
    // `ChildLocalizer`'s scratch locals invalid non-nullable types).
    Type refType = curr->ref->type.with(Nullable);
    Index refScratch = builder.addVar(func, refType);
    replaceCurrent(builder.makeBlock(
      {builder.makeLocalSet(refScratch, curr->ref),
       builder.makeDrop(curr->expected),
       builder.makeDrop(curr->replacement),
       builder.makeStructGet(curr->index,
                             builder.makeLocalGet(refScratch, refType),
                             curr->order,
                             curr->type)}));
  }

  void visitArrayGet(ArrayGet* curr) {
    if (curr->type == Type::unreachable) {
      return;
    }
    if (auto alloc = getOptimizedAlloc(curr->ref)) {
      Index idx = curr->index->cast<Const>()->value.getUnsigned();
      const auto& info = state.allocs[*alloc];
      if (idx >= info.fields.size()) {
        replaceCurrent(builder.makeSequence(builder.makeDrop(curr->ref),
                                            builder.makeUnreachable()));
        return;
      }
      const auto& elem = info.fields[idx];
      Expression* value =
        builder.makeLocalGet(info.fieldLocals[idx], elem.type);
      value = Bits::makePackedFieldGet(value, elem, curr->signed_, wasm);
      replaceCurrent(builder.makeSequence(builder.makeDrop(curr->ref), value));
    }
  }

  void visitArraySet(ArraySet* curr) {
    if (auto alloc = getOptimizedAlloc(curr->ref)) {
      Index idx = curr->index->cast<Const>()->value.getUnsigned();
      const auto& info = state.allocs[*alloc];
      if (idx >= info.fields.size()) {
        replaceCurrent(builder.makeBlock({builder.makeDrop(curr->ref),
                                          builder.makeDrop(curr->value),
                                          builder.makeUnreachable()}));
        return;
      }
      replaceCurrent(builder.makeSequence(
        builder.makeDrop(curr->ref),
        builder.makeLocalSet(info.fieldLocals[idx], curr->value)));
    }
  }

  void visitArrayRMW(ArrayRMW* curr) {
    if (curr->type == Type::unreachable) {
      return;
    }
    if (auto alloc = getOptimizedAlloc(curr->ref)) {
      Index idx = curr->index->cast<Const>()->value.getUnsigned();
      const auto& info = state.allocs[*alloc];
      if (idx >= info.fields.size()) {
        replaceCurrent(builder.makeBlock({builder.makeDrop(curr->ref),
                                          builder.makeDrop(curr->value),
                                          builder.makeUnreachable()}));
        return;
      }
      assert(!info.fields[idx].isPacked());
      emitRMW(curr->ref,
              curr->value,
              curr->op,
              info.fieldLocals[idx],
              info.fields[idx].type);
    }
  }

  void visitArrayCmpxchg(ArrayCmpxchg* curr) {
    if (curr->type == Type::unreachable ||
        curr->ref->type == Type::unreachable) {
      return;
    }
    auto refAlloc = getOptimizedAlloc(curr->ref);
    bool expCanMatch = canMatchHeapValue(curr->expected);
    if (refAlloc) {
      Index idx = curr->index->cast<Const>()->value.getUnsigned();
      const auto& info = state.allocs[*refAlloc];
      if (idx >= info.fields.size()) {
        replaceCurrent(builder.makeBlock({builder.makeDrop(curr->ref),
                                          builder.makeDrop(curr->expected),
                                          builder.makeDrop(curr->replacement),
                                          builder.makeUnreachable()}));
        return;
      }
      emitOptimizedRefCmpxchg(
        curr->ref, curr->expected, curr->replacement, expCanMatch, info, idx);
      return;
    }
    if (expCanMatch) {
      return;
    }
    // `curr->ref` is unoptimized while `curr->expected` is a non-escaping
    // allocation or dynamically unreachable, so `expected` cannot match the
    // element in memory. Stash `ref` and `index` in scratch locals before
    // dropping `expected` and `replacement` to preserve evaluation order, then
    // read the element directly.
    Type refType = curr->ref->type.with(Nullable);
    Index refScratch = builder.addVar(func, refType);
    Index indexScratch = builder.addVar(func, Type::i32);
    replaceCurrent(builder.makeBlock(
      {builder.makeLocalSet(refScratch, curr->ref),
       builder.makeLocalSet(indexScratch, curr->index),
       builder.makeDrop(curr->expected),
       builder.makeDrop(curr->replacement),
       builder.makeArrayGet(builder.makeLocalGet(refScratch, refType),
                            builder.makeLocalGet(indexScratch, Type::i32),
                            curr->order,
                            curr->type)}));
  }
};

struct Heap2Local : public WalkerPass<PostWalker<Heap2Local>> {
  bool isFunctionParallel() override { return true; }

  // Optimizer updates non-nullable local uses right after optimizing.
  bool requiresNonNullableLocalFixups() override { return false; }

  std::unique_ptr<Pass> create() override {
    return std::make_unique<Heap2Local>();
  }

  void doWalkFunction(Function* func) {
    Module& wasm = *getModule();
    if (!wasm.features.hasGC()) {
      return;
    }
    AnalysisState state;
    GraphBuilder(state, func, wasm).build();
    if (state.allocs.empty()) {
      // Nothing to do.
      return;
    }
    computeOrigins(state);
    if (!computeEscapes(state)) {
      return;
    }
    Optimizer(state, func, wasm).optimize();
  }
};

} // anonymous namespace

Pass* createHeap2LocalPass() { return new Heap2Local(); }

} // namespace wasm
