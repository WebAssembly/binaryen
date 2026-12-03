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

#include "pass.h"
#include "wasm.h"

namespace wasm {

struct StripToolchainAnnotations : public Pass {
  bool requiresNonNullableLocalFixups() override { return false; }

  void run(Module* module) override {
    // Iterate over all functions, including imports (which function-parallel
    // passes skip).
    for (auto& func : module->functions) {
      remove(func->funcAnnotations);

      auto& annotations = func->codeAnnotations;
      auto iter = annotations.begin();
      while (iter != annotations.end()) {
        auto& annotation = iter->second;
        remove(annotation);

        // If nothing remains, remove the entire annotation.
        if (annotation == CodeAnnotation()) {
          iter = annotations.erase(iter);
        } else {
          ++iter;
        }
      }
    }
  }

  // Remove all toolchain-specific annotations.
  void remove(CodeAnnotation& annotation) {
    annotation.removableIfUnused = false;
    annotation.jsCalled = false;
    annotation.idempotent = false;
    annotation.toolchainInline = std::nullopt;
    annotation.noReturn = false;
  }
};

Pass* createStripToolchainAnnotationsPass() {
  return new StripToolchainAnnotations();
}

} // namespace wasm
