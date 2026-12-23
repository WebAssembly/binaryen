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

#include "ir/match.h"
#include "literal.h"
#include "wasm-builder.h"
#include "gtest/gtest.h"

using namespace wasm;
using namespace wasm::Match;

namespace {

class MatchTest : public ::testing::Test {
protected:
  Module module;
  Builder builder{module};
};

TEST_F(MatchTest, InternalAny) {
  // Use a variable rather than a literal to avoid -Wliteral-conversion when
  // intentionally testing implicit float-to-int conversion.
  float f = 4.2f;

  EXPECT_TRUE(Internal::Any<int32_t>(nullptr).matches(0));
  EXPECT_TRUE(Internal::Any<int32_t>(nullptr).matches(1));
  EXPECT_TRUE(Internal::Any<int32_t>(nullptr).matches(-1));
  EXPECT_TRUE(Internal::Any<int32_t>(nullptr).matches(42LL));
  EXPECT_TRUE(Internal::Any<int32_t>(nullptr).matches(f));

  EXPECT_TRUE(Internal::Any<int64_t>(nullptr).matches(0));
  EXPECT_TRUE(Internal::Any<int64_t>(nullptr).matches(1));
  EXPECT_TRUE(Internal::Any<int64_t>(nullptr).matches(-1));
  EXPECT_TRUE(Internal::Any<int64_t>(nullptr).matches(42LL));
  EXPECT_TRUE(Internal::Any<int64_t>(nullptr).matches(f));

  EXPECT_TRUE(Internal::Any<float>(nullptr).matches(0));
  EXPECT_TRUE(Internal::Any<float>(nullptr).matches(1));
  EXPECT_TRUE(Internal::Any<float>(nullptr).matches(-1));
  EXPECT_TRUE(Internal::Any<float>(nullptr).matches(42LL));
  EXPECT_TRUE(Internal::Any<float>(nullptr).matches(f));

  EXPECT_TRUE(Internal::Any<double>(nullptr).matches(0));
  EXPECT_TRUE(Internal::Any<double>(nullptr).matches(1));
  EXPECT_TRUE(Internal::Any<double>(nullptr).matches(-1));
  EXPECT_TRUE(Internal::Any<double>(nullptr).matches(42LL));
  EXPECT_TRUE(Internal::Any<double>(nullptr).matches(f));

  // Working as intended: cannot convert `const char [6]' to double
  // EXPECT_TRUE(Internal::Any<double>(nullptr).matches("hello"));

  {
    int32_t val = 0xffffffff;
    EXPECT_TRUE(Internal::Any<int32_t>(&val).matches(0));
    EXPECT_EQ(val, 0);
    EXPECT_TRUE(Internal::Any<int32_t>(&val).matches(1));
    EXPECT_EQ(val, 1);
    EXPECT_TRUE(Internal::Any<int32_t>(&val).matches(-1));
    EXPECT_EQ(val, -1);
    EXPECT_TRUE(Internal::Any<int32_t>(&val).matches(42LL));
    EXPECT_EQ(val, 42);
    EXPECT_TRUE(Internal::Any<int32_t>(&val).matches(f));
    EXPECT_EQ(val, 4);
  }

  {
    Expression* expr = nullptr;
    Nop* nop = nullptr;

    Expression* builtExpr = builder.makeNop();
    Nop* builtNop = builder.makeNop();
    AtomicFence* builtFence = builder.makeAtomicFence(MemoryOrder::SeqCst);

    EXPECT_TRUE(Internal::Any(&expr).matches(builtExpr));
    EXPECT_EQ(expr, builtExpr);

    EXPECT_TRUE(Internal::Any(&expr).matches(builtNop));
    EXPECT_EQ(expr, builtNop);

    EXPECT_TRUE(Internal::Any(&expr).matches(builtFence));
    EXPECT_EQ(expr, builtFence);

    EXPECT_TRUE(Internal::Any(&nop).matches(builtExpr));
    EXPECT_EQ(nop, builtExpr);

    EXPECT_TRUE(Internal::Any(&nop).matches(builtNop));
    EXPECT_EQ(nop, builtNop);

    // Does NOT match sibling expression types. Bound variable unchanged.
    EXPECT_FALSE(Internal::Any(&nop).matches(builtFence));
    EXPECT_EQ(nop, builtNop);

    // Working as intended: invalid conversion from Expression** to Nop**
    // EXPECT_TRUE(Internal::Any<Nop*>(&expr).matches(builtExpr));
  }
}

TEST_F(MatchTest, InternalExact) {
  float f = 4.2f;

  EXPECT_TRUE(Internal::Exact<int32_t>(nullptr, 0).matches(0));
  EXPECT_TRUE(Internal::Exact<int32_t>(nullptr, 1).matches(1));
  EXPECT_TRUE(Internal::Exact<int32_t>(nullptr, -1).matches(-1));
  EXPECT_TRUE(Internal::Exact<int32_t>(nullptr, 42).matches(42LL));
  EXPECT_TRUE(Internal::Exact<int32_t>(nullptr, 4).matches(f));

  EXPECT_FALSE(Internal::Exact<int32_t>(nullptr, 1).matches(0));
  EXPECT_FALSE(Internal::Exact<int32_t>(nullptr, -1).matches(1));
  EXPECT_FALSE(Internal::Exact<int32_t>(nullptr, 42).matches(-1));
  EXPECT_FALSE(Internal::Exact<int32_t>(nullptr, 4).matches(42LL));
  EXPECT_FALSE(Internal::Exact<int32_t>(nullptr, 0).matches(f));

  {
    Expression* expr = nullptr;
    Nop* nop = nullptr;

    Nop* builtNop = builder.makeNop();
    Expression* builtExpr = builtNop;

    EXPECT_FALSE(Internal::Exact(&expr, expr).matches(builtExpr));
    EXPECT_TRUE(Internal::Exact(&expr, builtExpr).matches(builtExpr));
    EXPECT_EQ(expr, builtExpr);

    EXPECT_FALSE(Internal::Exact(&nop, nop).matches(builtNop));
    EXPECT_TRUE(Internal::Exact(&nop, builtNop).matches(builtNop));
    EXPECT_EQ(nop, builtNop);
    nop = nullptr;
    EXPECT_TRUE(Internal::Exact(&nop, builtNop).matches(builtExpr));
    EXPECT_EQ(nop, builtNop);
  }
}

TEST_F(MatchTest, InternalLiteral) {
  Literal i32Zero(int32_t(0));
  Literal i32One(int32_t(1));
  Literal i32Two(int32_t(2));
  Literal f32Zero(float(0));
  Literal f32One(float(1));
  Literal i64Zero(int64_t(0));
  Literal i64One(int64_t(1));
  Literal f64Zero(double(0));
  Literal f64One(double(1));

  auto anyBool = Internal::makeMatcher<Internal::BoolLit>(
    nullptr, Internal::Any<bool>(nullptr));
  EXPECT_TRUE(anyBool.matches(i32Zero));
  EXPECT_TRUE(anyBool.matches(i32One));
  EXPECT_FALSE(anyBool.matches(i32Two));
  EXPECT_FALSE(anyBool.matches(f32Zero));
  EXPECT_FALSE(anyBool.matches(f32One));
  EXPECT_FALSE(anyBool.matches(i64Zero));
  EXPECT_FALSE(anyBool.matches(i64One));
  EXPECT_FALSE(anyBool.matches(f64Zero));
  EXPECT_FALSE(anyBool.matches(f64One));

  auto anyi32 = Internal::makeMatcher<Internal::I32Lit>(
    nullptr, Internal::Any<int32_t>(nullptr));
  EXPECT_TRUE(anyi32.matches(i32Zero));
  EXPECT_TRUE(anyi32.matches(i32One));
  EXPECT_FALSE(anyi32.matches(f32Zero));
  EXPECT_FALSE(anyi32.matches(f32One));
  EXPECT_FALSE(anyi32.matches(i64Zero));
  EXPECT_FALSE(anyi32.matches(i64One));
  EXPECT_FALSE(anyi32.matches(f64Zero));
  EXPECT_FALSE(anyi32.matches(f64One));

  auto onei32 = Internal::makeMatcher<Internal::I32Lit>(
    nullptr, Internal::Exact<int32_t>(nullptr, 1));
  EXPECT_FALSE(onei32.matches(i32Zero));
  EXPECT_TRUE(onei32.matches(i32One));
  EXPECT_FALSE(onei32.matches(f32Zero));
  EXPECT_FALSE(onei32.matches(f32One));
  EXPECT_FALSE(onei32.matches(i64Zero));
  EXPECT_FALSE(onei32.matches(i64One));
  EXPECT_FALSE(onei32.matches(f64Zero));
  EXPECT_FALSE(onei32.matches(f64One));

  auto anyi64 = Internal::makeMatcher<Internal::I64Lit>(
    nullptr, Internal::Any<int64_t>(nullptr));
  EXPECT_FALSE(anyi64.matches(i32Zero));
  EXPECT_FALSE(anyi64.matches(i32One));
  EXPECT_FALSE(anyi64.matches(f32Zero));
  EXPECT_FALSE(anyi64.matches(f32One));
  EXPECT_TRUE(anyi64.matches(i64Zero));
  EXPECT_TRUE(anyi64.matches(i64One));
  EXPECT_FALSE(anyi64.matches(f64Zero));
  EXPECT_FALSE(anyi64.matches(f64One));

  auto onei64 = Internal::makeMatcher<Internal::I64Lit>(
    nullptr, Internal::Exact<int64_t>(nullptr, 1));
  EXPECT_FALSE(onei64.matches(i32Zero));
  EXPECT_FALSE(onei64.matches(i32One));
  EXPECT_FALSE(onei64.matches(f32Zero));
  EXPECT_FALSE(onei64.matches(f32One));
  EXPECT_FALSE(onei64.matches(i64Zero));
  EXPECT_TRUE(onei64.matches(i64One));
  EXPECT_FALSE(onei64.matches(f64Zero));
  EXPECT_FALSE(onei64.matches(f64One));

  auto anyint = Internal::makeMatcher<Internal::IntLit>(
    nullptr, Internal::Any<int64_t>(nullptr));
  EXPECT_TRUE(anyint.matches(i32Zero));
  EXPECT_TRUE(anyint.matches(i32One));
  EXPECT_FALSE(anyint.matches(f32Zero));
  EXPECT_FALSE(anyint.matches(f32One));
  EXPECT_TRUE(anyint.matches(i64Zero));
  EXPECT_TRUE(anyint.matches(i64One));
  EXPECT_FALSE(anyint.matches(f64Zero));
  EXPECT_FALSE(anyint.matches(f64One));

  auto oneint = Internal::makeMatcher<Internal::IntLit>(
    nullptr, Internal::Exact<int64_t>(nullptr, 1));
  EXPECT_FALSE(oneint.matches(i32Zero));
  EXPECT_TRUE(oneint.matches(i32One));
  EXPECT_FALSE(oneint.matches(f32Zero));
  EXPECT_FALSE(oneint.matches(f32One));
  EXPECT_FALSE(oneint.matches(i64Zero));
  EXPECT_TRUE(oneint.matches(i64One));
  EXPECT_FALSE(oneint.matches(f64Zero));
  EXPECT_FALSE(oneint.matches(f64One));

  auto anyf32 = Internal::makeMatcher<Internal::F32Lit>(
    nullptr, Internal::Any<float>(nullptr));
  EXPECT_FALSE(anyf32.matches(i32Zero));
  EXPECT_FALSE(anyf32.matches(i32One));
  EXPECT_TRUE(anyf32.matches(f32Zero));
  EXPECT_TRUE(anyf32.matches(f32One));
  EXPECT_FALSE(anyf32.matches(i64Zero));
  EXPECT_FALSE(anyf32.matches(i64One));
  EXPECT_FALSE(anyf32.matches(f64Zero));
  EXPECT_FALSE(anyf32.matches(f64One));

  auto onef32 = Internal::makeMatcher<Internal::F32Lit>(
    nullptr, Internal::Exact<float>(nullptr, 1));
  EXPECT_FALSE(onef32.matches(i32Zero));
  EXPECT_FALSE(onef32.matches(i32One));
  EXPECT_FALSE(onef32.matches(f32Zero));
  EXPECT_TRUE(onef32.matches(f32One));
  EXPECT_FALSE(onef32.matches(i64Zero));
  EXPECT_FALSE(onef32.matches(i64One));
  EXPECT_FALSE(onef32.matches(f64Zero));
  EXPECT_FALSE(onef32.matches(f64One));

  auto anyf64 = Internal::makeMatcher<Internal::F64Lit>(
    nullptr, Internal::Any<double>(nullptr));
  EXPECT_FALSE(anyf64.matches(i32Zero));
  EXPECT_FALSE(anyf64.matches(i32One));
  EXPECT_FALSE(anyf64.matches(f32Zero));
  EXPECT_FALSE(anyf64.matches(f32One));
  EXPECT_FALSE(anyf64.matches(i64Zero));
  EXPECT_FALSE(anyf64.matches(i64One));
  EXPECT_TRUE(anyf64.matches(f64Zero));
  EXPECT_TRUE(anyf64.matches(f64One));

  auto onef64 = Internal::makeMatcher<Internal::F64Lit>(
    nullptr, Internal::Exact<double>(nullptr, 1));
  EXPECT_FALSE(onef64.matches(i32Zero));
  EXPECT_FALSE(onef64.matches(i32One));
  EXPECT_FALSE(onef64.matches(f32Zero));
  EXPECT_FALSE(onef64.matches(f32One));
  EXPECT_FALSE(onef64.matches(i64Zero));
  EXPECT_FALSE(onef64.matches(i64One));
  EXPECT_FALSE(onef64.matches(f64Zero));
  EXPECT_TRUE(onef64.matches(f64One));

  auto anyfp = Internal::makeMatcher<Internal::FloatLit>(
    nullptr, Internal::Any<double>(nullptr));
  EXPECT_FALSE(anyfp.matches(i32Zero));
  EXPECT_FALSE(anyfp.matches(i32One));
  EXPECT_TRUE(anyfp.matches(f32Zero));
  EXPECT_TRUE(anyfp.matches(f32One));
  EXPECT_FALSE(anyfp.matches(i64Zero));
  EXPECT_FALSE(anyfp.matches(i64One));
  EXPECT_TRUE(anyfp.matches(f64Zero));
  EXPECT_TRUE(anyfp.matches(f64One));

  auto onefp = Internal::makeMatcher<Internal::FloatLit>(
    nullptr, Internal::Exact<double>(nullptr, 1));
  EXPECT_FALSE(onefp.matches(i32Zero));
  EXPECT_FALSE(onefp.matches(i32One));
  EXPECT_FALSE(onefp.matches(f32Zero));
  EXPECT_TRUE(onefp.matches(f32One));
  EXPECT_FALSE(onefp.matches(i64Zero));
  EXPECT_FALSE(onefp.matches(i64One));
  EXPECT_FALSE(onefp.matches(f64Zero));
  EXPECT_TRUE(onefp.matches(f64One));

  auto number = Internal::NumberLit(1);
  EXPECT_FALSE(number.matches(i32Zero));
  EXPECT_TRUE(number.matches(i32One));
  EXPECT_FALSE(number.matches(f32Zero));
  EXPECT_TRUE(number.matches(f32One));
  EXPECT_FALSE(number.matches(i64Zero));
  EXPECT_TRUE(number.matches(i64One));
  EXPECT_FALSE(number.matches(f64Zero));
  EXPECT_TRUE(number.matches(f64One));

  int64_t x = 0;
  Literal xLit;
  Literal imatched(int32_t(42));
  EXPECT_TRUE(Internal::makeMatcher<Internal::IntLit>(&xLit, Internal::Any(&x))
                .matches(imatched));
  EXPECT_EQ(xLit, imatched);
  EXPECT_EQ(x, 42);

  double f = 0;
  Literal fLit;
  Literal fmatched(double(42));
  EXPECT_TRUE(
    Internal::makeMatcher<Internal::FloatLit>(&fLit, Internal::Any(&f))
      .matches(fmatched));
  EXPECT_EQ(fLit, fmatched);
  EXPECT_EQ(f, 42.0);

  Literal numLit;
  Literal numMatched(1.0f);
  EXPECT_TRUE(Internal::NumberLit(&numLit, 1).matches(numMatched));
  EXPECT_EQ(numLit, numMatched);
}

TEST_F(MatchTest, InternalConst) {
  Const* c = builder.makeConst(Literal(int32_t(42)));
  Expression* constExpr = builder.makeConst(Literal(int32_t(43)));
  Expression* nop = builder.makeNop();

  Const* extractedConst = nullptr;
  Literal extractedLit;
  int32_t extractedInt = 0;

  auto matcher = Internal::makeMatcher<Const*>(
    &extractedConst,
    Internal::makeMatcher<Internal::I32Lit>(&extractedLit,
                                            Internal::Any(&extractedInt)));

  EXPECT_TRUE(matcher.matches(c));
  EXPECT_EQ(extractedConst, c);
  EXPECT_EQ(extractedLit, Literal(int32_t(42)));
  EXPECT_EQ(extractedInt, 42);

  EXPECT_TRUE(matcher.matches(constExpr));
  EXPECT_EQ(extractedConst, constExpr);
  EXPECT_EQ(extractedLit, Literal(int32_t(43)));
  EXPECT_EQ(extractedInt, 43);

  EXPECT_FALSE(matcher.matches(nop));
}

TEST_F(MatchTest, InternalUnary) {
  Expression* eqz32 =
    builder.makeUnary(EqZInt32, builder.makeConst(Literal(int32_t(0))));
  Expression* eqz64 =
    builder.makeUnary(EqZInt64, builder.makeConst(Literal(int64_t(0))));
  Expression* clz =
    builder.makeUnary(ClzInt32, builder.makeConst(Literal(int32_t(0))));
  Expression* nop = builder.makeNop();

  // Unary*
  Unary* out = nullptr;
  UnaryOp op;

  auto unMatcher = Internal::makeMatcher<Unary*>(
    &out, Internal::Any<UnaryOp>(&op), Internal::Any<Expression*>(nullptr));
  EXPECT_TRUE(unMatcher.matches(eqz32));
  EXPECT_EQ(out, eqz32);
  EXPECT_EQ(op, EqZInt32);
  EXPECT_TRUE(unMatcher.matches(eqz64));
  EXPECT_EQ(out, eqz64);
  EXPECT_EQ(op, EqZInt64);
  EXPECT_TRUE(unMatcher.matches(clz));
  EXPECT_EQ(out, clz);
  EXPECT_EQ(op, ClzInt32);
  EXPECT_FALSE(unMatcher.matches(nop));

  EXPECT_TRUE(matches(clz, unary(any())));
  EXPECT_TRUE(matches(eqz64, unary(&out, any())));
  EXPECT_EQ(out, eqz64);
  EXPECT_TRUE(matches(eqz32, unary(&op, any())));
  EXPECT_EQ(op, EqZInt32);

  // Internal::UnaryOpKindT
  out = nullptr;

  auto eqz32Matcher = Internal::makeMatcher<Internal::UnaryOpKindT>(
    &out, EqZInt32, Internal::Any<Expression*>(nullptr));
  EXPECT_TRUE(eqz32Matcher.matches(eqz32));
  EXPECT_EQ(out, eqz32);
  EXPECT_FALSE(eqz32Matcher.matches(eqz64));
  EXPECT_FALSE(eqz32Matcher.matches(clz));
  EXPECT_FALSE(eqz32Matcher.matches(nop));

  // Internal::AbstractUnaryOpKind
  out = nullptr;

  auto eqzMatcher = Internal::makeMatcher<Internal::AbstractUnaryOpKind>(
    &out, Abstract::EqZ, Internal::Any<Expression*>(nullptr));
  EXPECT_TRUE(eqzMatcher.matches(eqz32));
  EXPECT_EQ(out, eqz32);
  EXPECT_TRUE(eqzMatcher.matches(eqz64));
  EXPECT_EQ(out, eqz64);
  EXPECT_FALSE(eqzMatcher.matches(clz));
  EXPECT_FALSE(eqzMatcher.matches(nop));
}

TEST_F(MatchTest, InternalBinary) {
  Expression* eq32 = builder.makeBinary(EqInt32,
                                        builder.makeConst(Literal(int32_t(0))),
                                        builder.makeConst(Literal(int32_t(0))));
  Expression* eq64 = builder.makeBinary(EqInt64,
                                        builder.makeConst(Literal(int64_t(0))),
                                        builder.makeConst(Literal(int64_t(0))));
  Expression* add = builder.makeBinary(AddInt32,
                                       builder.makeConst(Literal(int32_t(0))),
                                       builder.makeConst(Literal(int32_t(0))));
  Expression* nop = builder.makeNop();

  // Binary*
  Binary* out = nullptr;
  BinaryOp op;

  auto binMatcher =
    Internal::makeMatcher<Binary*>(&out,
                                   Internal::Any<BinaryOp>(&op),
                                   Internal::Any<Expression*>(nullptr),
                                   Internal::Any<Expression*>(nullptr));
  EXPECT_TRUE(binMatcher.matches(eq32));
  EXPECT_EQ(out, eq32);
  EXPECT_EQ(op, EqInt32);
  EXPECT_TRUE(binMatcher.matches(eq64));
  EXPECT_EQ(out, eq64);
  EXPECT_EQ(op, EqInt64);
  EXPECT_TRUE(binMatcher.matches(add));
  EXPECT_EQ(out, add);
  EXPECT_EQ(op, AddInt32);
  EXPECT_FALSE(binMatcher.matches(nop));

  EXPECT_TRUE(matches(add, binary(any(), any())));
  EXPECT_TRUE(matches(eq64, binary(&out, any(), any())));
  EXPECT_EQ(out, eq64);
  EXPECT_TRUE(matches(eq32, binary(&op, any(), any())));
  EXPECT_EQ(op, EqInt32);

  // Internal::BinaryOpKindT
  out = nullptr;

  auto eq32Matcher = Internal::makeMatcher<Internal::BinaryOpKindT>(
    &out,
    EqInt32,
    Internal::Any<Expression*>(nullptr),
    Internal::Any<Expression*>(nullptr));
  EXPECT_TRUE(eq32Matcher.matches(eq32));
  EXPECT_EQ(out, eq32);
  EXPECT_FALSE(eq32Matcher.matches(eq64));
  EXPECT_FALSE(eq32Matcher.matches(add));
  EXPECT_FALSE(eq32Matcher.matches(nop));

  // Internal::AbstractBinaryOpKind
  out = nullptr;

  auto eqMatcher = Internal::makeMatcher<Internal::AbstractBinaryOpKind>(
    &out,
    Abstract::Eq,
    Internal::Any<Expression*>(nullptr),
    Internal::Any<Expression*>(nullptr));
  EXPECT_TRUE(eqMatcher.matches(eq32));
  EXPECT_EQ(out, eq32);
  EXPECT_TRUE(eqMatcher.matches(eq64));
  EXPECT_EQ(out, eq64);
  EXPECT_FALSE(eqMatcher.matches(add));
  EXPECT_FALSE(eqMatcher.matches(nop));
}

TEST_F(MatchTest, InternalSelect) {
  auto zero = [&]() { return builder.makeConst(Literal(int32_t(0))); };
  auto one = [&]() { return builder.makeConst(Literal(int32_t(1))); };

  auto constMatcher = [](int32_t c) {
    return Internal::makeMatcher<Const*>(
      nullptr,
      Internal::makeMatcher<Internal::I32Lit>(
        nullptr, Internal::Exact<int32_t>(nullptr, c)));
  };

  // NB: `makeSelect` takes the condition first for some reason
  Expression* leftOne = builder.makeSelect(zero(), one(), zero());
  Expression* rightOne = builder.makeSelect(zero(), zero(), one());
  Expression* condOne = builder.makeSelect(one(), zero(), zero());

  Select* out = nullptr;

  auto zeroesMatcher = Internal::makeMatcher<Select*>(
    &out, constMatcher(0), constMatcher(0), constMatcher(0));
  EXPECT_FALSE(zeroesMatcher.matches(leftOne));
  EXPECT_FALSE(zeroesMatcher.matches(rightOne));
  EXPECT_FALSE(zeroesMatcher.matches(condOne));

  auto leftMatcher = Internal::makeMatcher<Select*>(
    &out, constMatcher(1), constMatcher(0), constMatcher(0));
  EXPECT_TRUE(leftMatcher.matches(leftOne));
  EXPECT_EQ(out, leftOne);
  EXPECT_FALSE(leftMatcher.matches(rightOne));
  EXPECT_FALSE(leftMatcher.matches(condOne));

  auto rightMatcher = Internal::makeMatcher<Select*>(
    &out, constMatcher(0), constMatcher(1), constMatcher(0));
  EXPECT_FALSE(rightMatcher.matches(leftOne));
  EXPECT_TRUE(rightMatcher.matches(rightOne));
  EXPECT_EQ(out, rightOne);
  EXPECT_FALSE(rightMatcher.matches(condOne));

  auto condMatcher = Internal::makeMatcher<Select*>(
    &out, constMatcher(0), constMatcher(0), constMatcher(1));
  EXPECT_FALSE(condMatcher.matches(leftOne));
  EXPECT_FALSE(condMatcher.matches(rightOne));
  EXPECT_TRUE(condMatcher.matches(condOne));
  EXPECT_EQ(out, condOne);
}

TEST_F(MatchTest, If) {
  auto zero = [&]() { return builder.makeConst(Literal(int32_t(0))); };
  auto one = [&]() { return builder.makeConst(Literal(int32_t(1))); };

  Expression* ifNoElse = builder.makeIf(one(), zero());
  Expression* ifWithElse = builder.makeIf(one(), zero(), one());
  Expression* nop = builder.makeNop();

  If* out = nullptr;
  If** outPtr = &out;

  EXPECT_TRUE(matches(ifNoElse, if_(i32(1), i32(0))));
  EXPECT_TRUE(matches(ifNoElse, if_(&out, i32(1), i32(0))));
  EXPECT_EQ(out, ifNoElse);
  out = nullptr;
  EXPECT_TRUE(matches(ifNoElse, if_(outPtr, i32(1), i32(0))));
  EXPECT_EQ(out, ifNoElse);
  EXPECT_FALSE(matches(ifNoElse, if_(i32(0), i32(0))));
  EXPECT_FALSE(matches(ifNoElse, if_(i32(1), i32(1))));
  EXPECT_FALSE(matches(ifNoElse, if_(any(), any(), any())));
  EXPECT_FALSE(matches(ifNoElse, if_(&out, any(), any(), any())));

  out = nullptr;
  EXPECT_FALSE(matches(ifWithElse, if_(any(), any())));
  EXPECT_FALSE(matches(ifWithElse, if_(&out, any(), any())));
  EXPECT_TRUE(matches(ifWithElse, if_(i32(1), i32(0), i32(1))));
  EXPECT_TRUE(matches(ifWithElse, if_(&out, i32(1), i32(0), i32(1))));
  EXPECT_EQ(out, ifWithElse);
  EXPECT_FALSE(matches(ifWithElse, if_(i32(0), i32(0), i32(1))));
  EXPECT_FALSE(matches(ifWithElse, if_(i32(1), i32(1), i32(1))));
  EXPECT_FALSE(matches(ifWithElse, if_(i32(1), i32(0), i32(0))));

  EXPECT_FALSE(matches(nop, if_(any(), any())));
  EXPECT_FALSE(matches(nop, if_(any(), any(), any())));
}

TEST_F(MatchTest, RefIsNull) {
  Expression* refNull = builder.makeRefNull(HeapType::none);
  Expression* isNull = builder.makeRefIsNull(refNull);
  Expression* nop = builder.makeNop();

  RefIsNull* out = nullptr;
  Expression* val = nullptr;

  EXPECT_TRUE(matches(isNull, refIsNull(any(&val))));
  EXPECT_EQ(val, refNull);
  val = nullptr;
  EXPECT_TRUE(matches(isNull, refIsNull(&out, any(&val))));
  EXPECT_EQ(out, isNull);
  EXPECT_EQ(val, refNull);
  EXPECT_FALSE(matches(isNull, refIsNull(i32(0))));
  EXPECT_FALSE(matches(nop, refIsNull(any())));
}

TEST_F(MatchTest, RefTest) {
  Expression* ref = builder.makeLocalGet(0, Type(HeapType::any, Nullable));
  Type nonNullEq = Type(HeapType::eq, NonNullable);
  Type nullEq = Type(HeapType::eq, Nullable);
  Expression* testNonNull = builder.makeRefTest(ref, nonNullEq);
  Expression* testNull = builder.makeRefTest(ref, nullEq);
  Expression* nop = builder.makeNop();

  RefTest* out = nullptr;
  Type typeOut = Type::none;
  Expression* val = nullptr;

  EXPECT_TRUE(matches(testNonNull, refTest(any(&val))));
  EXPECT_EQ(val, ref);

  val = nullptr;
  EXPECT_TRUE(matches(testNonNull, refTest(&out, any(&val))));
  EXPECT_EQ(out, testNonNull);
  EXPECT_EQ(val, ref);

  val = nullptr;
  EXPECT_TRUE(matches(testNonNull, refTest(&typeOut, any(&val))));
  EXPECT_EQ(typeOut, nonNullEq);
  EXPECT_EQ(val, ref);

  val = nullptr;
  EXPECT_TRUE(matches(testNonNull, refTest(nonNullEq, any(&val))));
  EXPECT_EQ(val, ref);
  EXPECT_FALSE(matches(testNull, refTest(nonNullEq, any())));
  EXPECT_TRUE(matches(testNull, refTest(nullEq, any())));

  out = nullptr;
  typeOut = Type::none;
  val = nullptr;
  EXPECT_TRUE(matches(testNull, refTest(&out, &typeOut, any(&val))));
  EXPECT_EQ(out, testNull);
  EXPECT_EQ(typeOut, nullEq);
  EXPECT_EQ(val, ref);

  out = nullptr;
  val = nullptr;
  EXPECT_TRUE(matches(testNonNull, refTest(&out, nonNullEq, any(&val))));
  EXPECT_EQ(out, testNonNull);
  EXPECT_EQ(val, ref);
  EXPECT_FALSE(matches(testNull, refTest(&out, nonNullEq, any())));

  EXPECT_FALSE(matches(nop, refTest(any())));
}

} // namespace
