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
// Removes toolchain-specific annotations from the IR. Typically this should be
// done after toolchain optimizations no longer need the annotations, and before
// shipping the final wasm (VMs do not need these toolchain annotations).
//

#include "ir/module-utils.h"
#include "pass.h"
#include "wasm.h"

namespace wasm {

namespace {

struct StripToolchainAnnotations : public Pass {
  bool requiresNonNullableLocalFixups() override { return false; }

  void run(Module* module) override {
    // Strip annotations on imports directly, as function-parallel passes only
    // run on defined functions.
    ModuleUtils::iterImportedFunctions(*module, [&](Function* func) {
      assert(func->codeAnnotations.empty());
      remove(func->funcAnnotations);
    });

    // Strip annotations on defined functions in parallel. This pass itself
    // cannot be function-parallel both because it handles imports and because
    // modifying funcAnnotations could race with passes that read them.
    struct Inner : public WalkerPass<PostWalker<Inner>> {
      bool isFunctionParallel() override { return true; }

      bool requiresNonNullableLocalFixups() override { return false; }

      std::unique_ptr<Pass> create() override {
        return std::make_unique<Inner>();
      }

      void doWalkFunction(Function* func) {
        remove(func->funcAnnotations);

        auto& annotations = func->codeAnnotations;
        auto iter = annotations.begin();
        while (iter != annotations.end()) {
          auto& annotation = iter->second;
          remove(annotation);

          // If nothing remains, remove the entire annotation.
          if (annotation.empty()) {
            iter = annotations.erase(iter);
          } else {
            ++iter;
          }
        }
      }
    };

    Inner().run(getPassRunner(), module);
  }

  // Remove all toolchain-specific annotations.
  static void remove(CodeAnnotation& annotation) {
    annotation.removableIfUnused = false;
    annotation.jsCalled = false;
    annotation.idempotent = false;
    annotation.toolchainInline = std::nullopt;
    annotation.noReturn = false;
  }
};

} // anonymous namespace

Pass* createStripToolchainAnnotationsPass() {
  return new StripToolchainAnnotations();
}

} // namespace wasm
