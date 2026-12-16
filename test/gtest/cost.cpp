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

#include "ir/cost.h"
#include "wasm.h"
#include "gtest/gtest.h"

using namespace wasm;

TEST(CostTest, LocalGet) {
  // Some optimizations assume that the cost of a get is zero, e.g. local-cse.
  LocalGet get;
  EXPECT_EQ(CostAnalyzer(&get).cost, 0u);
}
