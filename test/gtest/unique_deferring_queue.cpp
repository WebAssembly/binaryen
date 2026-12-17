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

#include "support/unique_deferring_queue.h"
#include "gtest/gtest.h"

using namespace wasm;

TEST(UniqueDeferredQueueTest, Basic) {
  UniqueDeferredQueue<int> queue;
  queue.push(1);
  queue.push(2);
  queue.push(3);
  queue.push(2);
  // first in was 1
  EXPECT_EQ(queue.pop(), 1);
  // next in was 2, but it was added later, so we defer to then, and get the 3
  EXPECT_EQ(queue.pop(), 3);
  EXPECT_EQ(queue.pop(), 2);
  EXPECT_TRUE(queue.empty());
}

TEST(UniqueDeferredQueueTest, Clear) {
  UniqueDeferredQueue<int> queue;
  queue.push(1);
  queue.push(2);
  EXPECT_EQ(queue.pop(), 1);
  // clearing clears the queue
  queue.clear();
  EXPECT_TRUE(queue.empty());
}

TEST(UniqueDeferredQueueTest, Nonrepeating) {
  UniqueNonrepeatingDeferredQueue<int> queue;
  queue.push(1);
  EXPECT_EQ(queue.pop(), 1);
  queue.push(1);
  // We never repeat values in this queue, so the last push of 1 is ignored.
  EXPECT_TRUE(queue.empty());
  // But new values work.
  queue.push(2);
  EXPECT_EQ(queue.pop(), 2);
}
