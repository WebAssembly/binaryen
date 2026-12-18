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

#include "ir/bits.h"
#include "wasm.h"
#include "gtest/gtest.h"

using namespace wasm;
using namespace Bits;

TEST(BitsTest, GetMaxBitsI32) {
  Const c0, c1;
  Binary b;

  b.left = &c0;
  b.right = &c1;

  c0.type = Type::i32;
  c1.type = Type::i32;
  b.type = Type::i32;

  c0.value = Literal(int32_t(0));
  EXPECT_EQ(getMaxBits(&c0), 0u);
  c0.value = Literal(int32_t(1));
  EXPECT_EQ(getMaxBits(&c0), 1u);
  c0.value = Literal(int32_t(2));
  EXPECT_EQ(getMaxBits(&c0), 2u);
  c0.value = Literal(int32_t(0x80000));
  EXPECT_EQ(getMaxBits(&c0), 20u);
  c0.value = Literal(int32_t(-1));
  EXPECT_EQ(getMaxBits(&c0), 32u);

  b.op = AddInt32;
  c0.value = Literal(int32_t(0xFFFF));
  c1.value = Literal(int32_t(0x11));
  EXPECT_EQ(getMaxBits(&b), 17u);
  c0.value = Literal(int32_t(-1));
  c1.value = Literal(int32_t(2));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(-1));
  c1.value = Literal(int32_t(-1));
  EXPECT_EQ(getMaxBits(&b), 32u);

  b.op = SubInt32;
  c0.value = Literal(int32_t(0xFFFF));
  c1.value = Literal(int32_t(0x11));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(-1));
  c1.value = Literal(int32_t(2));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(2));
  c1.value = Literal(int32_t(-1));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(0));
  c1.value = Literal(int32_t(1));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(0x7FFFFFF0));
  c1.value = Literal(int32_t(0x7FFFFFFF));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(1));
  c1.value = Literal(int32_t(1));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(0));
  c1.value = Literal(int32_t(0x7FFFFFFF));
  EXPECT_EQ(getMaxBits(&b), 32u);

  b.op = MulInt32;
  c0.value = Literal(int32_t(0xFFFF));
  c1.value = Literal(int32_t(0x11));
  EXPECT_EQ(getMaxBits(&b), 21u);
  c0.value = Literal(int32_t(0));
  c1.value = Literal(int32_t(1));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(int32_t(1));
  c1.value = Literal(int32_t(0));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(int32_t(3));
  c1.value = Literal(int32_t(3));
  EXPECT_EQ(getMaxBits(&b), 4u);
  c0.value = Literal(int32_t(2));
  c1.value = Literal(int32_t(-2));
  EXPECT_EQ(getMaxBits(&b), 32u);

  b.op = DivSInt32;
  c0.value = Literal(int32_t(0));
  c1.value = Literal(int32_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int32_t(1));
  c1.value = Literal(int32_t(2));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int32_t(0xFF));
  c1.value = Literal(int32_t(0xFF));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(int32_t(-1));
  c1.value = Literal(int32_t(1));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(-1));
  c1.value = Literal(int32_t(2));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(0x7FFFFFFF));
  c1.value = Literal(int32_t(3));
  EXPECT_EQ(getMaxBits(&b), 30u);
  c0.value = Literal(int32_t(0x0000FFFF));
  c1.value = Literal(int32_t(0xFF));
  EXPECT_EQ(getMaxBits(&b), 9u);
  c0.value = Literal(int32_t(0x00001000));
  c1.value = Literal(int32_t(0x00000FFF));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(int32_t(0x80000000));
  c1.value = Literal(int32_t(-1));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(2));
  c1.value = Literal(int32_t(-2));
  EXPECT_EQ(getMaxBits(&b), 32u);

  b.op = DivUInt32;
  c0.value = Literal(uint32_t(0));
  c1.value = Literal(uint32_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(uint32_t(1));
  c1.value = Literal(uint32_t(2));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(uint32_t(0xFF));
  c1.value = Literal(uint32_t(0xFF));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(uint32_t(-1));
  c1.value = Literal(uint32_t(1));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(uint32_t(-1));
  c1.value = Literal(uint32_t(2));
  EXPECT_EQ(getMaxBits(&b), 31u);
  c0.value = Literal(uint32_t(0x7FFFFFFF));
  c1.value = Literal(uint32_t(3));
  EXPECT_EQ(getMaxBits(&b), 30u);
  c0.value = Literal(int32_t(0x0000FFFF));
  c1.value = Literal(int32_t(0xFF));
  EXPECT_EQ(getMaxBits(&b), 9u);
  c0.value = Literal(int32_t(0x00001000));
  c1.value = Literal(int32_t(0x00000FFF));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(uint32_t(0x80000000));
  c1.value = Literal(uint32_t(-1));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(uint32_t(2));
  c1.value = Literal(uint32_t(-2));
  EXPECT_EQ(getMaxBits(&b), 0u);

  b.op = RemSInt32;
  c0.value = Literal(int32_t(0));
  c1.value = Literal(int32_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int32_t(0));
  c1.value = Literal(int32_t(-1));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int32_t(1));
  c1.value = Literal(int32_t(2));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(int32_t(-1));
  c1.value = Literal(int32_t(2));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(3));
  c1.value = Literal(int32_t(-1));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int32_t(0xFF));
  c1.value = Literal(int32_t(-4));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(int32_t(0xFF));
  c1.value = Literal(int32_t(-5));
  EXPECT_EQ(getMaxBits(&b), 3u);
  c0.value = Literal(int32_t(-1));
  c1.value = Literal(int32_t(-4));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(0x7FFFFFFF));
  c1.value = Literal(int32_t(0x80000000));
  EXPECT_EQ(getMaxBits(&b), 31u);
  c0.value = Literal(int32_t(3));
  c1.value = Literal(int32_t(0x80000000));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(int32_t(0x7FFFFFFF));
  c1.value = Literal(int32_t(0x7FFFFFFF));
  EXPECT_EQ(getMaxBits(&b), 31u);

  b.op = RemUInt32;
  c0.value = Literal(uint32_t(0));
  c1.value = Literal(uint32_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(uint32_t(0));
  c1.value = Literal(uint32_t(-1));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(uint32_t(1));
  c1.value = Literal(uint32_t(2));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(uint32_t(-1));
  c1.value = Literal(uint32_t(2));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(uint32_t(3));
  c1.value = Literal(uint32_t(-1));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(uint32_t(0x7FFFFFFF));
  c1.value = Literal(uint32_t(0x7FFFFFFF));
  EXPECT_EQ(getMaxBits(&b), 31u);

  b.op = AndInt32;
  c0.value = Literal(int32_t(0));
  c1.value = Literal(int32_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int32_t(0xF));
  c1.value = Literal(int32_t(0));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int32_t(3));
  c1.value = Literal(int32_t(3));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(int32_t(-1));
  c1.value = Literal(int32_t(3));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(int32_t(3));
  c1.value = Literal(int32_t(-1));
  EXPECT_EQ(getMaxBits(&b), 2u);

  b.op = OrInt32;
  c0.value = Literal(int32_t(0));
  c1.value = Literal(int32_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 4u);
  c0.value = Literal(int32_t(0xF));
  c1.value = Literal(int32_t(0));
  EXPECT_EQ(getMaxBits(&b), 4u);
  c0.value = Literal(int32_t(3));
  c1.value = Literal(int32_t(3));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(int32_t(-1));
  c1.value = Literal(int32_t(3));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(3));
  c1.value = Literal(int32_t(-1));
  EXPECT_EQ(getMaxBits(&b), 32u);

  b.op = XorInt32;
  c0.value = Literal(int32_t(0));
  c1.value = Literal(int32_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 4u);
  c0.value = Literal(int32_t(0xF));
  c1.value = Literal(int32_t(0));
  EXPECT_EQ(getMaxBits(&b), 4u);
  c0.value = Literal(int32_t(3));
  c1.value = Literal(int32_t(3));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(int32_t(-1));
  c1.value = Literal(int32_t(3));
  EXPECT_EQ(getMaxBits(&b), 32u);
  c0.value = Literal(int32_t(3));
  c1.value = Literal(int32_t(-1));
  EXPECT_EQ(getMaxBits(&b), 32u);
}

TEST(BitsTest, GetMaxBitsI64) {
  Const c0, c1;
  Binary b;

  b.left = &c0;
  b.right = &c1;

  c0.type = Type::i64;
  c1.type = Type::i64;
  b.type = Type::i64;

  c0.value = Literal(int64_t(0));
  EXPECT_EQ(getMaxBits(&c0), 0u);
  c0.value = Literal(int64_t(1));
  EXPECT_EQ(getMaxBits(&c0), 1u);
  c0.value = Literal(int64_t(2));
  EXPECT_EQ(getMaxBits(&c0), 2u);
  c0.value = Literal(int64_t(0x80000));
  EXPECT_EQ(getMaxBits(&c0), 20u);
  c0.value = Literal(int64_t(-1));
  EXPECT_EQ(getMaxBits(&c0), 64u);

  b.op = AddInt64;
  c0.value = Literal(int64_t(0xFFFF));
  c1.value = Literal(int64_t(0x11));
  EXPECT_EQ(getMaxBits(&b), 17u);
  c0.value = Literal(int64_t(-1));
  c1.value = Literal(int64_t(2));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(-1));
  c1.value = Literal(int64_t(-1));
  EXPECT_EQ(getMaxBits(&b), 64u);

  b.op = SubInt64;
  c0.value = Literal(int64_t(0xFFFF));
  c1.value = Literal(int64_t(0x11));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(-1));
  c1.value = Literal(int64_t(2));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(2));
  c1.value = Literal(int64_t(-1));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(0));
  c1.value = Literal(int64_t(1));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(0x7FFFFFFFFFFFFFF0));
  c1.value = Literal(int64_t(0x7FFFFFFFFFFFFFFF));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(1));
  c1.value = Literal(int64_t(1));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(0));
  c1.value = Literal(int64_t(0x7FFFFFFFFFFFFFFF));
  EXPECT_EQ(getMaxBits(&b), 64u);

  b.op = MulInt64;
  c0.value = Literal(int64_t(0xFFFF));
  c1.value = Literal(int64_t(0x11));
  EXPECT_EQ(getMaxBits(&b), 21u);
  c0.value = Literal(int64_t(0));
  c1.value = Literal(int64_t(1));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(int64_t(1));
  c1.value = Literal(int64_t(0));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(int64_t(3));
  c1.value = Literal(int64_t(3));
  EXPECT_EQ(getMaxBits(&b), 4u);
  c0.value = Literal(int64_t(2));
  c1.value = Literal(int64_t(-2));
  EXPECT_EQ(getMaxBits(&b), 64u);

  b.op = DivSInt64;
  c0.value = Literal(int64_t(0));
  c1.value = Literal(int64_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int64_t(1));
  c1.value = Literal(int64_t(2));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int64_t(0xFF));
  c1.value = Literal(int64_t(0xFF));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(int64_t(-1));
  c1.value = Literal(int64_t(1));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(-1));
  c1.value = Literal(int64_t(2));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(0x7FFFFFFFFFFFFFFF));
  c1.value = Literal(int64_t(3));
  EXPECT_EQ(getMaxBits(&b), 62u);
  c0.value = Literal(int64_t(0x8000000000000000));
  c1.value = Literal(int64_t(-1));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(2));
  c1.value = Literal(int64_t(-2));
  EXPECT_EQ(getMaxBits(&b), 64u);

  b.op = DivUInt64;
  c0.value = Literal(uint64_t(0));
  c1.value = Literal(uint64_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(uint64_t(1));
  c1.value = Literal(uint64_t(2));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(uint64_t(0xFF));
  c1.value = Literal(uint64_t(0xFF));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(uint64_t(-1));
  c1.value = Literal(uint64_t(1));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(uint64_t(-1));
  c1.value = Literal(uint64_t(2));
  EXPECT_EQ(getMaxBits(&b), 63u);
  c0.value = Literal(uint64_t(0x7FFFFFFFFFFFFFFF));
  c1.value = Literal(uint64_t(3));
  EXPECT_EQ(getMaxBits(&b), 62u);
  c0.value = Literal(uint64_t(0x8000000000000000));
  c1.value = Literal(uint64_t(-1));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(uint64_t(2));
  c1.value = Literal(uint64_t(-2));
  EXPECT_EQ(getMaxBits(&b), 0u);

  b.op = RemSInt64;
  c0.value = Literal(int64_t(0));
  c1.value = Literal(int64_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int64_t(0));
  c1.value = Literal(int64_t(-1));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int64_t(1));
  c1.value = Literal(int64_t(2));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(int64_t(-1));
  c1.value = Literal(int64_t(2));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(3));
  c1.value = Literal(int64_t(-1));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int64_t(0xFF));
  c1.value = Literal(int64_t(-4));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(int64_t(0xFF));
  c1.value = Literal(int64_t(-5));
  EXPECT_EQ(getMaxBits(&b), 3u);
  c0.value = Literal(int64_t(-1));
  c1.value = Literal(int64_t(-4));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(0x7FFFFFFFFFFFFFFF));
  c1.value = Literal(int64_t(0x8000000000000000));
  EXPECT_EQ(getMaxBits(&b), 63u);
  c0.value = Literal(int64_t(3));
  c1.value = Literal(int64_t(0x8000000000000000));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(int64_t(0x7FFFFFFFFFFFFFFF));
  c1.value = Literal(int64_t(0x7FFFFFFFFFFFFFFF));
  EXPECT_EQ(getMaxBits(&b), 63u);

  b.op = RemUInt64;
  c0.value = Literal(uint64_t(0));
  c1.value = Literal(uint64_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(uint64_t(0));
  c1.value = Literal(uint64_t(-1));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(uint64_t(1));
  c1.value = Literal(uint64_t(2));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(uint64_t(-1));
  c1.value = Literal(uint64_t(2));
  EXPECT_EQ(getMaxBits(&b), 1u);
  c0.value = Literal(uint64_t(3));
  c1.value = Literal(uint64_t(-1));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(uint64_t(0x7FFFFFFFFFFFFFFF));
  c1.value = Literal(uint64_t(0x7FFFFFFFFFFFFFFF));
  EXPECT_EQ(getMaxBits(&b), 63u);

  b.op = AndInt64;
  c0.value = Literal(int64_t(0));
  c1.value = Literal(int64_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int64_t(0xF));
  c1.value = Literal(int64_t(0));
  EXPECT_EQ(getMaxBits(&b), 0u);
  c0.value = Literal(int64_t(3));
  c1.value = Literal(int64_t(3));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(int64_t(-1));
  c1.value = Literal(int64_t(3));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(int64_t(3));
  c1.value = Literal(int64_t(-1));
  EXPECT_EQ(getMaxBits(&b), 2u);

  b.op = OrInt64;
  c0.value = Literal(int64_t(0));
  c1.value = Literal(int64_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 4u);
  c0.value = Literal(int64_t(0xF));
  c1.value = Literal(int64_t(0));
  EXPECT_EQ(getMaxBits(&b), 4u);
  c0.value = Literal(int64_t(3));
  c1.value = Literal(int64_t(3));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(int64_t(-1));
  c1.value = Literal(int64_t(3));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(3));
  c1.value = Literal(int64_t(-1));
  EXPECT_EQ(getMaxBits(&b), 64u);

  b.op = XorInt64;
  c0.value = Literal(int64_t(0));
  c1.value = Literal(int64_t(0xF));
  EXPECT_EQ(getMaxBits(&b), 4u);
  c0.value = Literal(int64_t(0xF));
  c1.value = Literal(int64_t(0));
  EXPECT_EQ(getMaxBits(&b), 4u);
  c0.value = Literal(int64_t(3));
  c1.value = Literal(int64_t(3));
  EXPECT_EQ(getMaxBits(&b), 2u);
  c0.value = Literal(int64_t(-1));
  c1.value = Literal(int64_t(3));
  EXPECT_EQ(getMaxBits(&b), 64u);
  c0.value = Literal(int64_t(3));
  c1.value = Literal(int64_t(-1));
  EXPECT_EQ(getMaxBits(&b), 64u);
}

TEST(BitsTest, GetMaxBitsUnary) {
  Const c0;
  Unary u;
  c0.type = Type::i32;
  u.value = &c0;

  u.type = Type::i64;

  u.op = ExtendUInt32;
  c0.value = Literal(int32_t(0));
  EXPECT_EQ(getMaxBits(&u), 0u);
  c0.value = Literal(int32_t(1));
  EXPECT_EQ(getMaxBits(&u), 1u);
  c0.value = Literal(int32_t(0xF));
  EXPECT_EQ(getMaxBits(&u), 4u);
  c0.value = Literal(int32_t(-1));
  EXPECT_EQ(getMaxBits(&u), 32u);

  u.op = ExtendSInt32;
  c0.value = Literal(int32_t(0));
  EXPECT_EQ(getMaxBits(&u), 0u);
  c0.value = Literal(int32_t(1));
  EXPECT_EQ(getMaxBits(&u), 1u);
  c0.value = Literal(int32_t(0xF));
  EXPECT_EQ(getMaxBits(&u), 4u);
  c0.value = Literal(int32_t(0x7FFFFFFF));
  EXPECT_EQ(getMaxBits(&u), 31u);
  c0.value = Literal(int32_t(0x80000000));
  EXPECT_EQ(getMaxBits(&u), 64u);
  c0.value = Literal(int32_t(-1));
  EXPECT_EQ(getMaxBits(&u), 64u);

  u.type = Type::i32;
  c0.type = Type::i64;

  u.op = WrapInt64;
  c0.value = Literal(int64_t(0));
  EXPECT_EQ(getMaxBits(&u), 0u);
  c0.value = Literal(int64_t(0x7FFFFFFF));
  EXPECT_EQ(getMaxBits(&u), 31u);
  c0.value = Literal(int64_t(0xFFFFFFFF));
  EXPECT_EQ(getMaxBits(&u), 32u);
  c0.value = Literal(int64_t(0xFFFFFFFFFF));
  EXPECT_EQ(getMaxBits(&u), 32u);
  c0.value = Literal(int64_t(-1));
  EXPECT_EQ(getMaxBits(&u), 32u);

  u.type = Type::i32;
  c0.type = Type::i32;

  u.op = ExtendS8Int32;
  c0.value = Literal(int8_t(0));
  EXPECT_EQ(getMaxBits(&u), 0u);
  c0.value = Literal(int8_t(127));
  EXPECT_EQ(getMaxBits(&u), 7u);
  c0.value = Literal(int8_t(128));
  EXPECT_EQ(getMaxBits(&u), 32u);

  u.op = ExtendS16Int32;
  c0.value = Literal(int16_t(0));
  EXPECT_EQ(getMaxBits(&u), 0u);
  c0.value = Literal(int16_t(0x7FFF));
  EXPECT_EQ(getMaxBits(&u), 15u);
  c0.value = Literal(int16_t(0x8000));
  EXPECT_EQ(getMaxBits(&u), 32u);

  u.type = Type::i64;
  c0.type = Type::i32;

  u.op = ExtendS8Int64;
  c0.value = Literal(int8_t(0));
  EXPECT_EQ(getMaxBits(&u), 0u);
  c0.value = Literal(int8_t(127));
  EXPECT_EQ(getMaxBits(&u), 7u);
  c0.value = Literal(int8_t(128));
  EXPECT_EQ(getMaxBits(&u), 64u);

  u.op = ExtendS16Int64;
  c0.value = Literal(int16_t(0));
  EXPECT_EQ(getMaxBits(&u), 0u);
  c0.value = Literal(int16_t(0x7FFF));
  EXPECT_EQ(getMaxBits(&u), 15u);
  c0.value = Literal(int16_t(0x8000));
  EXPECT_EQ(getMaxBits(&u), 64u);

  u.type = Type::i64;
  c0.type = Type::i64;

  u.op = ExtendS32Int64;
  c0.value = Literal(int64_t(0));
  EXPECT_EQ(getMaxBits(&u), 0u);
  c0.value = Literal(int64_t(0x7FFFFFFFLL));
  EXPECT_EQ(getMaxBits(&u), 31u);
  c0.value = Literal(int64_t(0xFFFFFFFFLL));
  EXPECT_EQ(getMaxBits(&u), 64u);
  c0.value = Literal(int64_t(-1LL));
  EXPECT_EQ(getMaxBits(&u), 64u);
}
<<<<<<< Updated upstream
=======

TEST(BitsTest, Select) {
  Const cond, t, f;
  cond.type = Type::i32;
  cond.value = Literal(int32_t(1));
  t.type = Type::i32;
  f.type = Type::i32;
  Select sel;
  sel.condition = &cond;
  sel.ifTrue = &t;
  sel.ifFalse = &f;
  sel.type = Type::i32;

  t.value = Literal(int32_t(3));
  f.value = Literal(int32_t(7));
  EXPECT_EQ(getMaxBits(&sel), 3u);

  t.value = Literal(int32_t(0));
  f.value = Literal(int32_t(1));
  EXPECT_EQ(getMaxBits(&sel), 1u);

  t.value = Literal(int32_t(-1));
  EXPECT_EQ(getMaxBits(&sel), 32u);

  // i64 select
  t.type = Type::i64;
  f.type = Type::i64;
  sel.type = Type::i64;
  t.value = Literal(int64_t(7));
  f.value = Literal(int64_t(15));
  EXPECT_EQ(getMaxBits(&sel), 4u);

  // Unreachable arm in select falls back conservatively.
  Unreachable unreach;
  sel.type = Type::i32;
  t.type = Type::i32;
  t.value = Literal(int32_t(1));
  sel.ifFalse = &unreach;
  EXPECT_EQ(getMaxBits(&sel), 32u);

  // getSignExtKeptBits on select
  Unary ext8, ext16;
  LocalGet lg;
  lg.type = Type::i32;
  ext8.op = ExtendS8Int32;
  ext8.type = Type::i32;
  ext8.value = &lg;
  ext16.op = ExtendS16Int32;
  ext16.type = Type::i32;
  ext16.value = &lg;
  sel.ifTrue = &ext8;
  sel.ifFalse = &ext8;
  EXPECT_EQ(getSignExtKeptBits(&sel), 8u);
  sel.ifFalse = &ext16;
  EXPECT_EQ(getSignExtKeptBits(&sel), 0u);
  sel.ifFalse = &lg;
  EXPECT_EQ(getSignExtKeptBits(&sel), 0u);
}

TEST(BitsTest, If) {
  Const cond, t, f;
  cond.type = Type::i32;
  cond.value = Literal(int32_t(1));
  t.type = Type::i32;
  f.type = Type::i32;
  Unreachable unreach;
  If iff;
  iff.condition = &cond;
  iff.ifTrue = &t;
  iff.ifFalse = &f;
  iff.type = Type::i32;

  t.value = Literal(int32_t(3));
  f.value = Literal(int32_t(7));
  EXPECT_EQ(getMaxBits(&iff), 3u);

  // One arm unreachable uses the other arm's bits.
  iff.ifFalse = &unreach;
  EXPECT_EQ(getMaxBits(&iff), 2u);
  iff.ifTrue = &unreach;
  iff.ifFalse = &f;
  EXPECT_EQ(getMaxBits(&iff), 3u);

  // Both arms unreachable falls back conservatively.
  iff.ifFalse = &unreach;
  EXPECT_EQ(getMaxBits(&iff), 32u);

  // getSignExtKeptBits on if
  Unary ext8, ext16;
  LocalGet lg;
  lg.type = Type::i32;
  ext8.op = ExtendS8Int32;
  ext8.type = Type::i32;
  ext8.value = &lg;
  ext16.op = ExtendS16Int32;
  ext16.type = Type::i32;
  ext16.value = &lg;
  iff.ifTrue = &ext8;
  iff.ifFalse = &ext8;
  EXPECT_EQ(getSignExtKeptBits(&iff), 8u);
  iff.ifFalse = &ext16;
  EXPECT_EQ(getSignExtKeptBits(&iff), 0u);
  iff.ifFalse = &unreach;
  EXPECT_EQ(getSignExtKeptBits(&iff), 8u);
  iff.ifTrue = &unreach;
  iff.ifFalse = &ext16;
  EXPECT_EQ(getSignExtKeptBits(&iff), 16u);
  iff.ifFalse = &unreach;
  EXPECT_EQ(getSignExtKeptBits(&iff), 0u);
  iff.ifTrue = &ext8;
  iff.ifFalse = &lg;
  EXPECT_EQ(getSignExtKeptBits(&iff), 0u);
}

TEST(BitsTest, PackedStructGet) {
  HeapType ht(Struct({Field(Field::i8, Mutable),
                      Field(Field::i16, Mutable),
                      Field(Type::i32, Mutable),
                      Field(Type::i64, Mutable)}));
  LocalGet ref;
  ref.type = Type(ht, Nullable);
  StructGet sg;
  sg.ref = &ref;
  sg.type = Type::i32;

  // Unsigned i8 / i16
  sg.signed_ = false;
  sg.index = 0;
  EXPECT_EQ(getMaxBits(&sg), 8u);
  EXPECT_EQ(getSignExtKeptBits(&sg), 0u);
  sg.index = 1;
  EXPECT_EQ(getMaxBits(&sg), 16u);
  EXPECT_EQ(getSignExtKeptBits(&sg), 0u);

  // Signed i8 / i16
  sg.signed_ = true;
  sg.index = 0;
  EXPECT_EQ(getMaxBits(&sg), 32u);
  EXPECT_EQ(getSignExtKeptBits(&sg), 8u);
  sg.index = 1;
  EXPECT_EQ(getMaxBits(&sg), 32u);
  EXPECT_EQ(getSignExtKeptBits(&sg), 16u);

  // Unpacked i32 / i64
  sg.signed_ = false;
  sg.index = 2;
  EXPECT_EQ(getMaxBits(&sg), 32u);
  EXPECT_EQ(getSignExtKeptBits(&sg), 0u);
  sg.index = 3;
  sg.type = Type::i64;
  EXPECT_EQ(getMaxBits(&sg), 64u);
  EXPECT_EQ(getSignExtKeptBits(&sg), 0u);

  // Bottom ref (ref.null none)
  RefNull rn;
  rn.type = Type(HeapType::none, Nullable);
  sg.ref = &rn;
  sg.index = 0;
  sg.type = Type::i32;
  sg.signed_ = false;
  EXPECT_EQ(getMaxBits(&sg), 32u);
  sg.signed_ = true;
  EXPECT_EQ(getSignExtKeptBits(&sg), 0u);
}

TEST(BitsTest, PackedArrayGet) {
  HeapType ht8(Array(Field(Field::i8, Mutable)));
  HeapType ht16(Array(Field(Field::i16, Mutable)));
  HeapType ht32(Array(Field(Type::i32, Mutable)));
  LocalGet ref, idx;
  idx.type = Type::i32;
  ArrayGet ag;
  ag.ref = &ref;
  ag.index = &idx;
  ag.type = Type::i32;

  ref.type = Type(ht8, Nullable);
  ag.signed_ = false;
  EXPECT_EQ(getMaxBits(&ag), 8u);
  EXPECT_EQ(getSignExtKeptBits(&ag), 0u);
  ag.signed_ = true;
  EXPECT_EQ(getMaxBits(&ag), 32u);
  EXPECT_EQ(getSignExtKeptBits(&ag), 8u);

  ref.type = Type(ht16, Nullable);
  ag.signed_ = false;
  EXPECT_EQ(getMaxBits(&ag), 16u);
  EXPECT_EQ(getSignExtKeptBits(&ag), 0u);
  ag.signed_ = true;
  EXPECT_EQ(getMaxBits(&ag), 32u);
  EXPECT_EQ(getSignExtKeptBits(&ag), 16u);

  ref.type = Type(ht32, Nullable);
  ag.signed_ = false;
  EXPECT_EQ(getMaxBits(&ag), 32u);
  EXPECT_EQ(getSignExtKeptBits(&ag), 0u);

  // Bottom ref (ref.null none)
  RefNull rn;
  rn.type = Type(HeapType::none, Nullable);
  ag.ref = &rn;
  ag.signed_ = false;
  EXPECT_EQ(getMaxBits(&ag), 32u);
  ag.signed_ = true;
  EXPECT_EQ(getSignExtKeptBits(&ag), 0u);
}

TEST(BitsTest, GetMaxBitsUnreachableAndOverestimate) {
  // An unreachable value is overestimated as 128 bits, the max of any wasm
  // type.
  Unreachable unreach;
  EXPECT_EQ(getMaxBits(&unreach), 128u);

  // Unreachable operands must not bypass max-bit checks in binary ops.
  {
    Const c1, c2;
    c1.type = c2.type = Type::i32;
    c1.value = Literal(int32_t(1));
    c2.value = Literal(int32_t(2));
    LocalGet lg;
    lg.type = Type::i32;

    Binary b;
    b.type = Type::i32;
    b.left = &unreach;
    b.right = &c1;

    b.op = AddInt32;
    EXPECT_EQ(getMaxBits(&b), 32u);
    b.op = MulInt32;
    EXPECT_EQ(getMaxBits(&b), 32u);
    b.op = ShlInt32;
    EXPECT_EQ(getMaxBits(&b), 32u);
    b.op = ShrSInt32;
    EXPECT_EQ(getMaxBits(&b), 32u);

    b.right = &c2;
    b.op = DivSInt32;
    EXPECT_EQ(getMaxBits(&b), 32u);
    b.op = DivUInt32;
    EXPECT_GE(getMaxBits(&b), 32u);
    b.op = RemSInt32;
    EXPECT_EQ(getMaxBits(&b), 32u);

    b.right = &lg;
    b.op = DivUInt32;
    EXPECT_GE(getMaxBits(&b), 32u);

    // Also test unreachable on the right and on both sides.
    b.left = &c1;
    b.right = &unreach;
    b.op = AddInt32;
    EXPECT_EQ(getMaxBits(&b), 32u);
    b.op = MulInt32;
    EXPECT_EQ(getMaxBits(&b), 32u);

    b.left = &unreach;
    b.op = AddInt32;
    EXPECT_EQ(getMaxBits(&b), 32u);
    b.op = MulInt32;
    EXPECT_EQ(getMaxBits(&b), 32u);
  }

  {
    Const c1, c2;
    c1.type = c2.type = Type::i64;
    c1.value = Literal(int64_t(1));
    c2.value = Literal(int64_t(2));
    LocalGet lg;
    lg.type = Type::i64;

    Binary b;
    b.type = Type::i64;
    b.left = &unreach;
    b.right = &c1;

    b.op = AddInt64;
    EXPECT_EQ(getMaxBits(&b), 64u);
    b.op = MulInt64;
    EXPECT_EQ(getMaxBits(&b), 64u);
    b.op = ShlInt64;
    EXPECT_EQ(getMaxBits(&b), 64u);
    b.op = ShrSInt64;
    EXPECT_EQ(getMaxBits(&b), 64u);

    b.right = &c2;
    b.op = DivSInt64;
    EXPECT_EQ(getMaxBits(&b), 64u);
    b.op = DivUInt64;
    EXPECT_GE(getMaxBits(&b), 64u);
    b.op = RemSInt64;
    EXPECT_EQ(getMaxBits(&b), 64u);

    b.right = &lg;
    b.op = DivUInt64;
    EXPECT_GE(getMaxBits(&b), 64u);
  }

  // Overestimates slightly above the type width (not just 128) must also
  // trigger the >= type max guards.
  struct OverestimateProvider : LocalInfoProvider {
    Index value;
    OverestimateProvider(Index value) : value(value) {}
    Index getMaxBitsForLocal(LocalGet*) const override { return value; }
    Index getSignExtKeptBitsForLocal(LocalGet*) const override { return 0; }
  };

  {
    OverestimateProvider lip(33);
    Provider provider(&lip);
    LocalGet lg;
    lg.type = Type::i32;
    Const c;
    c.type = Type::i32;
    c.value = Literal(int32_t(16));
    Binary b;
    b.type = Type::i32;
    b.left = &lg;
    b.right = &c;

    b.op = DivSInt32;
    EXPECT_EQ(provider.getMaxBits(&b), 32u);
    b.op = RemSInt32;
    EXPECT_EQ(provider.getMaxBits(&b), 32u);
    b.op = ShrSInt32;
    EXPECT_EQ(provider.getMaxBits(&b), 32u);
  }

  {
    OverestimateProvider lip(65);
    Provider provider(&lip);
    LocalGet lg;
    lg.type = Type::i64;
    Const c;
    c.type = Type::i64;
    c.value = Literal(int64_t(16));
    Binary b;
    b.type = Type::i64;
    b.left = &lg;
    b.right = &c;

    b.op = DivSInt64;
    EXPECT_EQ(provider.getMaxBits(&b), 64u);
    b.op = RemSInt64;
    EXPECT_EQ(provider.getMaxBits(&b), 64u);
    b.op = ShrSInt64;
    EXPECT_EQ(provider.getMaxBits(&b), 64u);
  }
}
>>>>>>> Stashed changes
