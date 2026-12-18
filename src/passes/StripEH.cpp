/*
 * Copyright 2023 WebAssembly Community Group participants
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
// Removes all EH instructions and tags. Removes catch blocks and converts
// 'throw's and 'throw_ref's into 'unreachable's. Any exception thrown will
// crash the program as they are now traps.
//
// Only removes unused 'exnref' locals and dead catch handlers left behind by
// 'try_table' and 'throw_ref' (as emitted by LLVM and translate-to-exnref).
// Other 'exnref' uses (function signatures, globals, tables, or standalone
// 'ref.null noexn') are not stripped.
//

#include <algorithm>

#include <ir/drop.h>
#include <ir/utils.h>

namespace wasm {

namespace {

bool hasExnVar(Function* func) {
  return std::ranges::any_of(
    func->vars, [](Type t) { return t.getFeatures().hasExceptionHandling(); });
}

struct StripEHImpl : public WalkerPass<PostWalker<StripEHImpl>> {
  bool isFunctionParallel() override { return true; }

  bool refinalize = false;
  bool hasTryTable = false;

  std::unique_ptr<Pass> create() override {
    return std::make_unique<StripEHImpl>();
  }

  void replaceWithUnreachable(Expression* curr) {
    auto& wasm = *getModule();
    Builder builder(wasm);
    replaceCurrent(getDroppedChildrenAndAppend(curr,
                                               wasm,
                                               getPassOptions(),
                                               builder.makeUnreachable(),
                                               DropMode::IgnoreParentEffects));
  }

  void visitThrow(Throw* curr) { replaceWithUnreachable(curr); }

  void visitThrowRef(ThrowRef* curr) { replaceWithUnreachable(curr); }

  void visitTry(Try* curr) {
    replaceCurrent(curr->body);
    refinalize = true;
  }

  void visitTryTable(TryTable* curr) {
    replaceCurrent(curr->body);
    refinalize = true;
    hasTryTable = true;
  }

  void visitFunction(Function* curr) {
    if (refinalize) {
      ReFinalize().walkFunctionInModule(curr, getModule());
    }
    bool exnVar = hasExnVar(curr);
    if (hasTryTable || exnVar) {
      // Unlike legacy 'try', 'try_table' leaves its catch handlers (and any
      // 'exnref' uses in them) outside the 'try_table'. Run DCE so now-dead
      // handlers are removed, and drop unused 'exnref' locals so disabling EH
      // still validates.
      PassRunner runner(getPassRunner());
      if (hasTryTable) {
        runner.add("dce");
      }
      if (exnVar) {
        runner.add("reorder-locals");
      }
      runner.runOnFunction(curr);
    }
  }
};

struct StripEH : public Pass {
  void run(Module* wasm) override {
    if (!wasm->features.hasExceptionHandling()) {
      return;
    }
    PassRunner runner(getPassRunner());
    // We run this as an inner pass to make it parallel. This StripEH pass
    // itself cannot be parallel because we need to disable the EH feature.
    runner.add(std::make_unique<StripEHImpl>());
    runner.run();
    wasm->removeTags([](Tag*) { return true; });
    wasm->features.disable(FeatureSet::ExceptionHandling);
  }
};

} // anonymous namespace

Pass* createStripEHPass() { return new StripEH(); }

} // namespace wasm
