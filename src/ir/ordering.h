/*
 * Copyright 2021 WebAssembly Community Group participants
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

#ifndef wasm_ir_reorderer_h
#define wasm_ir_reorderer_h

#include <ir/effects.h>
#include <wasm-builder.h>

namespace wasm {

//
// Given two expressions that appear in a specific order - first and then
// second - this helper creates a sequence in which we execute both (dropping
// second if it has a concrete type) and return the value of the first. If
// second has no unremovable side effects, this simply returns first. If the two
// expressions can be reordered, this returns
//
//   (drop(second), first)
//
// If side effects or |neverReorder| prevent that, it uses a local to save the
// value of the first, and returns it at the end,
//
//   (temp = first, drop(second), temp)
//
// (The drop is omitted when second already has type none.)
//
// The first expression is assumed to not be unreachable (otherwise, there is no
// value to get the result of). If the second is unreachable, this returns
// something with type unreachable (that avoids returning something with a
// concrete type, which might replace something with unreachable type - we want
// to keep the type the same, in most cases).
inline Expression* getResultOfFirst(Expression* first,
                                    Expression* second,
                                    Function* func,
                                    Module* wasm,
                                    const PassOptions& passOptions,
                                    bool neverReorder = false) {
  assert(first->type.isConcrete());

  Builder builder(*wasm);

  if (second->type == Type::unreachable) {
    // No value is actually consumed here. Emit something with unreachable type.
    // (Note that if we continued to the code below under --traps-never-happen,
    // or emitted second followed by first, then we would lose the unreachable
    // type.)
    return builder.makeSequence(builder.makeDrop(first), second);
  }

  EffectAnalyzer secondEffects(passOptions, *wasm, second);
  if (!secondEffects.hasUnremovableSideEffects()) {
    return first;
  }

  second = builder.dropIfConcretelyTyped(second);

  if (!neverReorder) {
    EffectAnalyzer firstEffects(passOptions, *wasm, first);
    if (!firstEffects.orderedBefore(secondEffects) &&
        !secondEffects.orderedBefore(firstEffects)) {
      return builder.makeSequence(second, first);
    }
  }

  auto type = first->type;
  auto index = Builder::addVar(func, type);
  return builder.makeBlock({builder.makeLocalSet(index, first),
                            second,
                            builder.makeLocalGet(index, type)});
}

} // namespace wasm

#endif // wasm_ir_reorderer_h
