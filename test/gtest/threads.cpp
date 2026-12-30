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

#include "support/threads.h"
#include "support/utilities.h"
#include "gtest/gtest.h"

#include <atomic>
#include <stdexcept>
#include <string>
#include <vector>

using namespace wasm;

TEST(ThreadPoolTest, BasicWork) {
  auto* pool = ThreadPool::get();
  size_t num = pool->size();

  std::atomic<size_t> finished(0);
  std::vector<std::function<ThreadWorkState()>> workers;
  for (size_t i = 0; i < num; i++) {
    workers.push_back([&finished]() -> ThreadWorkState {
      finished.fetch_add(1);
      return ThreadWorkState::Finished;
    });
  }
  pool->work(workers);
  EXPECT_EQ(finished.load(), num);
}

#ifdef THROW_ON_FATAL

TEST(ThreadPoolTest, ExceptionPropagates) {
  auto* pool = ThreadPool::get();
  size_t num = pool->size();

  std::vector<std::function<ThreadWorkState()>> workers;
  for (size_t i = 0; i < num; i++) {
    workers.push_back([i]() -> ThreadWorkState {
      if (i == 0) {
        throw std::runtime_error("worker failure");
      }
      return ThreadWorkState::Finished;
    });
  }

  try {
    pool->work(workers);
    FAIL() << "expected an exception from the worker";
  } catch (const std::runtime_error& e) {
    EXPECT_EQ(std::string(e.what()), "worker failure");
  }
}

TEST(ThreadPoolTest, OtherWorkersFinishBeforeRethrow) {
  auto* pool = ThreadPool::get();
  size_t num = pool->size();
  if (num < 2) {
    GTEST_SKIP() << "needs more than one worker thread";
  }

  std::atomic<size_t> finished(0);
  std::vector<std::function<ThreadWorkState()>> workers;
  for (size_t i = 0; i < num; i++) {
    workers.push_back([i, &finished]() -> ThreadWorkState {
      if (i == 0) {
        throw std::runtime_error("worker failure");
      }
      finished.fetch_add(1);
      return ThreadWorkState::Finished;
    });
  }

  EXPECT_THROW(pool->work(workers), std::runtime_error);
  // Every other worker must be done before the exception reaches the caller.
  EXPECT_EQ(finished.load(), num - 1);
}

TEST(ThreadPoolTest, FatalPropagates) {
  auto* pool = ThreadPool::get();
  size_t num = pool->size();

  std::vector<std::function<ThreadWorkState()>> workers;
  for (size_t i = 0; i < num; i++) {
    workers.push_back([i]() -> ThreadWorkState {
      if (i == 0) {
        Fatal() << "worker fatal";
      }
      return ThreadWorkState::Finished;
    });
  }

  try {
    pool->work(workers);
    FAIL() << "expected an exception from Fatal";
  } catch (const std::runtime_error& e) {
    EXPECT_EQ(std::string(e.what()), "Fatal: worker fatal");
  }
}

TEST(ThreadPoolTest, UsableAfterException) {
  auto* pool = ThreadPool::get();
  size_t num = pool->size();

  std::vector<std::function<ThreadWorkState()>> workers;
  for (size_t i = 0; i < num; i++) {
    workers.push_back([i]() -> ThreadWorkState {
      if (i == 0) {
        throw std::runtime_error("worker failure");
      }
      return ThreadWorkState::Finished;
    });
  }
  EXPECT_THROW(pool->work(workers), std::runtime_error);

  // The pool must still work after an exception.
  std::atomic<size_t> finished(0);
  workers.clear();
  for (size_t i = 0; i < num; i++) {
    workers.push_back([&finished]() -> ThreadWorkState {
      finished.fetch_add(1);
      return ThreadWorkState::Finished;
    });
  }
  pool->work(workers);
  EXPECT_EQ(finished.load(), num);
}

#endif // THROW_ON_FATAL
