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
