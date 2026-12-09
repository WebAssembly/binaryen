/*
 * Copyright 2020 WebAssembly Community Group participants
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
// match.h - Provides an easily extensible layered API for matching expression
// patterns and extracting their components. The low-level API provides modular
// building blocks for creating matchers for any data type and the high-level
// API provides a succinct and flexible interface for matching expressions and
// extracting useful information from them.

#ifndef wasm_ir_match_h
#define wasm_ir_match_h

#include <concepts>
#include <tuple>
#include <type_traits>
#include <utility>

#include "ir/abstract.h"
#include "wasm.h"

namespace wasm::Match {

// The available matchers are:
//
//  i32, i64, f32, f64
//
//    Match constants of the corresponding type. Takes zero or one argument. The
//    argument can be a specific value to match or it can be a pointer to a
//    value, Literal, or Const* at which to store the matched entity.
//
//  bval, ival, fval
//
//    Match any boolean, any integer or any floating point constant. Takes
//    neither, either, or both of two possible arguments: first, a pointer to a
//    value, Literal, or Const* at which to store the matched entity and second,
//    a specific value to match.
//
//  constant
//
//    Matches any numeric Const expression. Takes neither, either, or both of
//    two possible arguments: first, a pointer to either Literal or Const* at
//    which to store the matched entity and second, a specific value (given as
//    an int32_t) to match..
//
//  any
//
//    Matches any Expression. Optionally takes as an argument a pointer to
//    Expression* at which to store the matched Expression*.
//
//  unary
//
//    Matches Unary expressions. Takes an optional pointer to Unary* at which to
//    store the matched Unary*, followed by either a UnaryOp or an Abstract::Op
//    describing which unary expressions to match, followed by a matcher to
//    apply to the unary expression's operand.
//
//  binary
//
//    Matches Binary expressions. Takes an optional pointer to Binary* at which
//    to store the matched Binary*, followed by either a BinaryOp or an
//    Abstract::Op describing which binary expressions to match, followed by
//    matchers to apply to the binary expression's left and right operands.
//
//  select
//
//    Matches Select expressions. Takes an optional pointer to Select* at which
//    to store the matched Select*, followed by matchers to apply to the ifTrue,
//    ifFalse, and condition operands.
//
//  local
//
//    Matches LocalGet expressions. Takes an optional pointer to Index or
//    LocalGet* at which to store the matched local index or LocalGet*.
//
//  if_
//
//    Matches If expressions. Takes an optional pointer to If* at which to store
//    the matched If*, followed by matchers to apply to the condition and ifTrue
//    operands (matching an If without an else arm), or condition, ifTrue, and
//    ifFalse operands (matching an If with an else arm).
//
//  refIsNull
//
//    Matches RefIsNull expressions. Takes an optional pointer to RefIsNull* at
//    which to store the matched RefIsNull*, followed by a matcher to apply to
//    the value operand.
//
//  refTest
//
//    Matches RefTest expressions. Takes an optional pointer to RefTest* at
//    which to store the matched RefTest*, an optional Type or pointer to Type
//    describing or binding the castType, and a matcher to apply to the ref
//    operand.
//
//
// How to create new matchers:
//
//  Lets add a matcher for an expression type that is declared in wasm.h:
//
//    class Frozzle : public SpecificExpression<Expression::FrozzleId> {
//    public:
//      Expression* foo;
//      Expression* bar;
//      Expression* baz;
//    };
//
//  This expression is very simple; in order to match it, all we need to do is
//  apply other matchers to its subexpressions. The matcher infrastructure will
//  handle this automatically once we tell it how to access the subexpressions.
//  To tell the matcher infrastructure how many subexpressions there are we need
//  to specialize `NumComponents`.
//
//    template<> struct NumComponents<Frozzle*> {
//      static constexpr size_t value = 3;
//    };
//
//  And to tell the matcher infrastructure how to access those three
//  subexpressions, we need to specialize `GetComponent` three times.
//
//    template<> struct GetComponent<Frozzle*, 0> {
//      Expression* operator()(Frozzle* curr) { return curr->foo; }
//    };
//    template<> struct GetComponent<Frozzle*, 1> {
//      Expression* operator()(Frozzle* curr) { return curr->bar; }
//    };
//    template<> struct GetComponent<Frozzle*, 2> {
//      Expression* operator()(Frozzle* curr) { return curr->baz; }
//    };
//
//  For simple expressions, that's all we need to do to get a fully functional
//  matcher that we can construct and use like this, where S1, S2, and S3 are
//  the types of the submatchers to use and s1, s2, and s3 are instances of
//  those types:
//
//    Frozzle* extracted;
//    auto matcher = Matcher<Frozzle*, S1, S2, S3>(&extracted, s1, s2, s3);
//    if (matches(expr, matcher)) {
//      // `extracted` set to `expr` here
//    }
//
//  It's annoying to have to write out the types S1, S2, and S3 (partial CTAD is
//  not supported), so we provide `makeMatcher<Kind>(...)` to deduce the
//  submatcher types. Beyond that, it's useful to create public wrapper
//  functions to make the interface more compact.
//
//    template<class S1, class S2, class S3>
//    inline auto frozzle(Frozzle** binder, S1 s1, S2 s2, S3 s3) {
//      return makeMatcher<Frozzle*>(
//        binder, std::move(s1), std::move(s2), std::move(s3));
//    }
//    template<class S1, class S2, class S3>
//    inline auto frozzle(S1 s1, S2 s2, S3 s3) {
//      return frozzle(nullptr, std::move(s1), std::move(s2), std::move(s3));
//    }
//
//  Notice that we make the interface more compact by providing overloads with
//  and without the binder. Here is the final matcher usage:
//
//    Frozzle* extracted;
//    if (matches(expr, frozzle(&extracted, s1, s2, s3))) {
//      // `extracted` set to `expr` here
//    }
//
//  Some matchers are more complicated, though, because they need to do
//  something besides just applying submatchers to the components of an
//  expression. These matchers require slightly more work.
//
//
// Complex matchers:
//
//  Lets add a matcher that will match calls to functions whose names start with
//  certain prefixes. Since this is not a normal matcher for Call expressions,
//  we can't identify it by the Call* type. Instead, we have to create a new
//  identifier type, called a "Kind" for it.
//
//    struct PrefixCallKind {};
//
//  Next, since we're not in the common case of using a specific expression
//  pointer as our kind, we have to tell the matcher infrastructure what type of
//  thing this matcher matches. Since we want this matcher to be able to match
//  any given prefix, we also need the matcher to contain the given prefix as
//  state, and we need to tell the matcher infrastructure what type that state
//  is as well. To specify these types, we need to specialize
//  `KindTypeRegistry` for `PrefixCallKind`.
//
//    template<> struct KindTypeRegistry<PrefixCallKind> {
//      using matched_t = Call*;
//      using data_t = Name;
//    };
//
//  Note that because `matched_t` is set to a specific expression pointer, this
//  matcher will automatically be able to be applied to any `Expression*`, not
//  just `Call*`. If `matched_t` were not a specific expression pointer, this
//  matcher would only be able to be applied to types compatible with
//  `matched_t`. If a matcher does not need to store any state,
//  `KindTypeRegistry` defaults `data_t` to `unused_t`, and
//  `MatchSelf<Kind>::operator()` takes only `matched_t`.
//
//  Now we need to tell the matcher infrastructure what custom logic to apply
//  for this matcher. We do this by specializing `MatchSelf`.
//
//    template<> struct MatchSelf<PrefixCallKind> {
//      bool operator()(Call* curr, Name prefix) {
//        return curr->name.startsWith(prefix);
//      }
//    };
//
//  After this, everything is the same as in the simple matcher case. This
//  particular matcher doesn't need to recurse into any subcomponents, so we can
//  skip straight to creating the wrapper function.
//
//    inline auto prefixCall(Call** binder, Name prefix) {
//      return makeMatcher<PrefixCallKind>(binder, prefix);
//    }
//
//  Now we can use the new matcher:
//
//    Call* call;
//    if (matches(expr, prefixCall(&call, "__foo"))) {
//      // `call` set to `expr` here
//    }
//

// The main entrypoint for matching. If the match succeeds, all variables bound
// in the matcher will be set to their corresponding matched values. Otherwise,
// the value of the bound variables is unspecified and may have changed.
template<class Matcher> inline bool matches(Expression* expr, Matcher matcher) {
  return matcher.matches(expr);
}

namespace Internal {

struct unused_t {};

// Each matcher has a `Kind`, which controls how candidate values are
// destructured and inspected. For most matchers, `Kind` is a pointer to the
// matched subtype of Expression, but when there are multiple matchers for the
// same kind of expression, they are disambiguated by having different `Kind`s.
// In this case, or if the matcher matches something besides a pointer to a
// subtype of Expression, or if the matcher requires additional state, the
// matched type and the type of additional state must be associated with the
// `Kind` via a specialization of `KindTypeRegistry`.
template<class Kind> struct KindTypeRegistry {
  // The matched type
  using matched_t = void;
  // The type of additional state needed to perform a match. Can be set to
  // `unused_t` if it's not needed.
  using data_t = unused_t;
};

// Given a `Kind`, produce the type `matched_t` that is matched by that Kind and
// the type `candidate_t` that is the type of the parameter of the `matches`
// method. These types are only different if `matched_t` is a pointer to a
// subtype of Expression, in which case `candidate_t` is Expression*.
template<class Kind> struct MatchTypes {
  using matched_t = typename std::conditional_t<
    std::is_base_of<Expression, std::remove_pointer_t<Kind>>::value,
    Kind,
    typename KindTypeRegistry<Kind>::matched_t>;

  static constexpr bool isExpr =
    std::is_base_of<Expression, std::remove_pointer_t<matched_t>>::value;

  using candidate_t =
    typename std::conditional_t<isExpr, Expression*, matched_t>;
};

template<class Kind> using matched_t = typename MatchTypes<Kind>::matched_t;
template<class Kind> using candidate_t = typename MatchTypes<Kind>::candidate_t;
template<class Kind> using data_t = typename KindTypeRegistry<Kind>::data_t;

// Casts `candidate` from Expression* to `matched_t<Kind>` if it is a
// specific expression subtype; otherwise forwards `candidate` directly.
template<class Kind>
inline bool dynCastCandidate(candidate_t<Kind> candidate,
                             matched_t<Kind>& out) {
  if constexpr (std::is_base_of_v<Expression,
                                  std::remove_pointer_t<matched_t<Kind>>> &&
                !std::is_same_v<Expression*, matched_t<Kind>>) {
    out = candidate->template dynCast<std::remove_pointer_t<matched_t<Kind>>>();
    return out != nullptr;
  } else {
    out = candidate;
    return true;
  }
}

// Matchers can optionally specialize this to perform custom matching logic
// before recursing into submatchers, potentially short-circuiting the match.
// Uses a struct because partial specialization of functions is not allowed.
template<class Kind> struct MatchSelf {
  bool operator()(matched_t<Kind>)
    requires std::same_as<data_t<Kind>, unused_t>
  {
    return true;
  }
  bool operator()(matched_t<Kind>, data_t<Kind>)
    requires(!std::same_as<data_t<Kind>, unused_t>)
  {
    return true;
  }
};

// Used to statically ensure that each matcher has the correct number of
// submatchers. This needs to be specialized for each kind of matcher that has
// submatchers.
template<class Kind> struct NumComponents {
  static constexpr size_t value = 0;
};

// Every kind of matcher needs to partially specialize this for each of its
// components. Each specialization should define
//
//   T operator()(matched_t<Kind>)
//
// where T is the component's type. Components will be matched from first to
// last. Uses a struct instead of a function because partial specialization of
// functions is not allowed.
template<class Kind, size_t pos> struct GetComponent;

template<class Kind, class... Matchers> struct Matcher {
  static_assert(sizeof...(Matchers) == NumComponents<Kind>::value,
                "Unexpected number of submatchers");

  matched_t<Kind>* binder;
  [[no_unique_address]] data_t<Kind> data{};
  [[no_unique_address]] std::tuple<Matchers...> submatchers;

  Matcher(matched_t<Kind>* binder, Matchers... submatchers)
    requires std::same_as<data_t<Kind>, unused_t>
    : binder(binder), submatchers(std::move(submatchers)...) {}

  Matcher(matched_t<Kind>* binder, data_t<Kind> data, Matchers... submatchers)
    requires(!std::same_as<data_t<Kind>, unused_t>)
    : binder(binder), data(std::move(data)),
      submatchers(std::move(submatchers)...) {}

  inline bool matches(candidate_t<Kind> candidate) {
    matched_t<Kind> casted;
    if (!dynCastCandidate<Kind>(candidate, casted)) {
      return false;
    }
    if (binder != nullptr) {
      *binder = casted;
    }
    if constexpr (std::same_as<data_t<Kind>, unused_t>) {
      if (!MatchSelf<Kind>{}(casted)) {
        return false;
      }
    } else {
      if (!MatchSelf<Kind>{}(casted, data)) {
        return false;
      }
    }
    return [&]<size_t... I>(std::index_sequence<I...>) {
      return (
        std::get<I>(submatchers).matches(GetComponent<Kind, I>{}(casted)) &&
        ...);
    }(std::make_index_sequence<sizeof...(Matchers)>{});
  }
};

template<class Kind, class... Matchers>
  requires std::same_as<data_t<Kind>, unused_t>
inline auto makeMatcher(matched_t<Kind>* binder, Matchers&&... submatchers) {
  return Matcher<Kind, std::decay_t<Matchers>...>(
    binder, std::forward<Matchers>(submatchers)...);
}

template<class Kind, class... Matchers>
  requires(!std::same_as<data_t<Kind>, unused_t>)
inline auto makeMatcher(matched_t<Kind>* binder,
                        data_t<Kind> data,
                        Matchers&&... submatchers) {
  return Matcher<Kind, std::decay_t<Matchers>...>(
    binder, std::move(data), std::forward<Matchers>(submatchers)...);
}

// Concrete low-level matcher implementations. Not intended for direct external
// use.

// Any<T>: matches any value of the expected type
template<class T> struct AnyKind {};
template<class T> struct KindTypeRegistry<AnyKind<T>> {
  using matched_t = T;
  using data_t = unused_t;
};
template<class T> inline auto Any(T* binder = nullptr) {
  return makeMatcher<AnyKind<T>>(binder);
}

// Exact<T>: matches exact values of the expected type
template<class T> struct ExactKind {};
template<class T> struct KindTypeRegistry<ExactKind<T>> {
  using matched_t = T;
  using data_t = T;
};
template<class T> struct MatchSelf<ExactKind<T>> {
  bool operator()(T self, T expected) { return self == expected; }
};
template<class T> inline auto Exact(T* binder, T data) {
  return makeMatcher<ExactKind<T>>(binder, std::move(data));
}
template<class T> inline auto Exact(T data) {
  return Exact<T>(nullptr, std::move(data));
}

// {Bool,I32,I64,Int,F32,F64,Float,Number}Lit:
// match `Literal` of the expected `Type`
struct BoolLK {
  static bool matchType(Literal lit) {
    return lit.type == Type::i32 && (uint32_t)lit.geti32() <= 1U;
  }
  static bool getVal(Literal lit) { return lit.geti32() != 0; }
};
struct I32LK {
  static bool matchType(Literal lit) { return lit.type == Type::i32; }
  static int32_t getVal(Literal lit) { return lit.geti32(); }
};
struct I64LK {
  static bool matchType(Literal lit) { return lit.type == Type::i64; }
  static int64_t getVal(Literal lit) { return lit.geti64(); }
};
struct IntLK {
  static bool matchType(Literal lit) { return lit.type.isInteger(); }
  static int64_t getVal(Literal lit) { return lit.getInteger(); }
};
struct F32LK {
  static bool matchType(Literal lit) { return lit.type == Type::f32; }
  static float getVal(Literal lit) { return lit.getf32(); }
};
struct F64LK {
  static bool matchType(Literal lit) { return lit.type == Type::f64; }
  static double getVal(Literal lit) { return lit.getf64(); }
};
struct FloatLK {
  static bool matchType(Literal lit) { return lit.type.isFloat(); }
  static double getVal(Literal lit) { return lit.getFloat(); }
};
template<class T> struct LitKind {
  using val_t = decltype(T::getVal(std::declval<Literal>()));
};
template<class T> struct KindTypeRegistry<LitKind<T>> {
  using matched_t = Literal;
  using data_t = unused_t;
};
template<class T> struct MatchSelf<LitKind<T>> {
  bool operator()(Literal lit) { return T::matchType(lit); }
};
template<class T> struct NumComponents<LitKind<T>> {
  static constexpr size_t value = 1;
};
template<class T> struct GetComponent<LitKind<T>, 0> {
  auto operator()(Literal lit) { return T::getVal(lit); }
};
using BoolLit = LitKind<BoolLK>;
using I32Lit = LitKind<I32LK>;
using I64Lit = LitKind<I64LK>;
using IntLit = LitKind<IntLK>;
using F32Lit = LitKind<F32LK>;
using F64Lit = LitKind<F64LK>;
using FloatLit = LitKind<FloatLK>;
struct NumberLitKind {};
template<> struct KindTypeRegistry<NumberLitKind> {
  using matched_t = Literal;
  using data_t = int32_t;
};
template<> struct MatchSelf<NumberLitKind> {
  bool operator()(Literal lit, int32_t expected) {
    return lit.type.isNumber() &&
           Literal::makeFromInt32(expected, lit.type) == lit;
  }
};
inline auto NumberLit(Literal* binder, int32_t expected) {
  return makeMatcher<NumberLitKind>(binder, expected);
}
inline auto NumberLit(int32_t expected) { return NumberLit(nullptr, expected); }

// Const
template<> struct NumComponents<Const*> {
  static constexpr size_t value = 1;
};
template<> struct GetComponent<Const*, 0> {
  Literal operator()(Const* c) { return c->value; }
};

// Helpers for matching a Const expression with a typed Literal submatcher.
template<class Lit, class S>
inline auto ConstLit(Const** constBinder, Literal* litBinder, S&& submatcher) {
  return makeMatcher<Const*>(
    constBinder, makeMatcher<Lit>(litBinder, std::forward<S>(submatcher)));
}
template<class Lit> inline auto ConstLit() {
  return ConstLit<Lit>(nullptr, nullptr, Any<typename Lit::val_t>());
}
template<class Lit> inline auto ConstLit(typename Lit::val_t val) {
  return ConstLit<Lit>(nullptr, nullptr, Exact(val));
}
template<class Lit> inline auto ConstLit(typename Lit::val_t* binder) {
  return ConstLit<Lit>(nullptr, nullptr, Any(binder));
}
template<class Lit> inline auto ConstLit(Literal* binder) {
  return ConstLit<Lit>(nullptr, binder, Any<typename Lit::val_t>());
}
template<class Lit> inline auto ConstLit(Const** binder) {
  return ConstLit<Lit>(binder, nullptr, Any<typename Lit::val_t>());
}
template<class Lit>
inline auto ConstLit(Literal* binder, typename Lit::val_t val) {
  return ConstLit<Lit>(nullptr, binder, Exact(val));
}
template<class Lit>
inline auto ConstLit(Const** binder, typename Lit::val_t val) {
  return ConstLit<Lit>(binder, nullptr, Exact(val));
}

// Unary, UnaryOp and AbstractUnaryOp
template<> struct NumComponents<Unary*> {
  static constexpr size_t value = 2;
};
template<> struct GetComponent<Unary*, 0> {
  UnaryOp operator()(Unary* curr) { return curr->op; }
};
template<> struct GetComponent<Unary*, 1> {
  Expression* operator()(Unary* curr) { return curr->value; }
};
struct UnaryOpK {
  using Op = UnaryOp;
  static UnaryOp getOp(Type, Op op) { return op; }
};
struct AbstractUnaryOpK {
  using Op = Abstract::Op;
  static UnaryOp getOp(Type type, Abstract::Op op) {
    return Abstract::getUnary(type, op);
  }
};
template<class T> struct UnaryOpKind {};
template<class T> struct KindTypeRegistry<UnaryOpKind<T>> {
  using matched_t = Unary*;
  using data_t = typename T::Op;
};
template<class T> struct MatchSelf<UnaryOpKind<T>> {
  bool operator()(Unary* curr, typename T::Op op) {
    return curr->op == T::getOp(curr->value->type, op);
  }
};
template<class T> struct NumComponents<UnaryOpKind<T>> {
  static constexpr size_t value = 1;
};
template<class T> struct GetComponent<UnaryOpKind<T>, 0> {
  Expression* operator()(Unary* curr) { return curr->value; }
};
using UnaryOpKindT = UnaryOpKind<UnaryOpK>;
using AbstractUnaryOpKind = UnaryOpKind<AbstractUnaryOpK>;

// Binary, BinaryOp and AbstractBinaryOp
template<> struct NumComponents<Binary*> {
  static constexpr size_t value = 3;
};
template<> struct GetComponent<Binary*, 0> {
  BinaryOp operator()(Binary* curr) { return curr->op; }
};
template<> struct GetComponent<Binary*, 1> {
  Expression* operator()(Binary* curr) { return curr->left; }
};
template<> struct GetComponent<Binary*, 2> {
  Expression* operator()(Binary* curr) { return curr->right; }
};
struct BinaryOpK {
  using Op = BinaryOp;
  static BinaryOp getOp(Type, Op op) { return op; }
};
struct AbstractBinaryOpK {
  using Op = Abstract::Op;
  static BinaryOp getOp(Type type, Abstract::Op op) {
    return Abstract::getBinary(type, op);
  }
};
template<class T> struct BinaryOpKind {};
template<class T> struct KindTypeRegistry<BinaryOpKind<T>> {
  using matched_t = Binary*;
  using data_t = typename T::Op;
};
template<class T> struct MatchSelf<BinaryOpKind<T>> {
  bool operator()(Binary* curr, typename T::Op op) {
    return curr->op == T::getOp(curr->left->type, op);
  }
};
template<class T> struct NumComponents<BinaryOpKind<T>> {
  static constexpr size_t value = 2;
};
template<class T> struct GetComponent<BinaryOpKind<T>, 0> {
  Expression* operator()(Binary* curr) { return curr->left; }
};
template<class T> struct GetComponent<BinaryOpKind<T>, 1> {
  Expression* operator()(Binary* curr) { return curr->right; }
};
using BinaryOpKindT = BinaryOpKind<BinaryOpK>;
using AbstractBinaryOpKind = BinaryOpKind<AbstractBinaryOpK>;

// Select
template<> struct NumComponents<Select*> {
  static constexpr size_t value = 3;
};
template<> struct GetComponent<Select*, 0> {
  Expression* operator()(Select* curr) { return curr->ifTrue; }
};
template<> struct GetComponent<Select*, 1> {
  Expression* operator()(Select* curr) { return curr->ifFalse; }
};
template<> struct GetComponent<Select*, 2> {
  Expression* operator()(Select* curr) { return curr->condition; }
};

// LocalGet
template<> struct NumComponents<LocalGet*> {
  static constexpr size_t value = 1;
};
template<> struct GetComponent<LocalGet*, 0> {
  Index operator()(LocalGet* curr) { return curr->index; }
};

// If (without else) and IfElse (with else)
struct IfKind {};
template<> struct KindTypeRegistry<IfKind> {
  using matched_t = If*;
  using data_t = unused_t;
};
template<> struct MatchSelf<IfKind> {
  bool operator()(If* curr) { return !curr->ifFalse; }
};
template<> struct NumComponents<IfKind> {
  static constexpr size_t value = 2;
};
template<> struct GetComponent<IfKind, 0> {
  Expression* operator()(If* curr) { return curr->condition; }
};
template<> struct GetComponent<IfKind, 1> {
  Expression* operator()(If* curr) { return curr->ifTrue; }
};

struct IfElseKind {};
template<> struct KindTypeRegistry<IfElseKind> {
  using matched_t = If*;
  using data_t = unused_t;
};
template<> struct MatchSelf<IfElseKind> {
  bool operator()(If* curr) { return curr->ifFalse != nullptr; }
};
template<> struct NumComponents<IfElseKind> {
  static constexpr size_t value = 3;
};
template<> struct GetComponent<IfElseKind, 0> {
  Expression* operator()(If* curr) { return curr->condition; }
};
template<> struct GetComponent<IfElseKind, 1> {
  Expression* operator()(If* curr) { return curr->ifTrue; }
};
template<> struct GetComponent<IfElseKind, 2> {
  Expression* operator()(If* curr) { return curr->ifFalse; }
};

// RefIsNull
template<> struct NumComponents<RefIsNull*> {
  static constexpr size_t value = 1;
};
template<> struct GetComponent<RefIsNull*, 0> {
  Expression* operator()(RefIsNull* curr) { return curr->value; }
};

// RefTest
template<> struct NumComponents<RefTest*> {
  static constexpr size_t value = 2;
};
template<> struct GetComponent<RefTest*, 0> {
  Type operator()(RefTest* curr) { return curr->castType; }
};
template<> struct GetComponent<RefTest*, 1> {
  Expression* operator()(RefTest* curr) { return curr->ref; }
};

} // namespace Internal

// Public matching API

inline auto bval() { return Internal::ConstLit<Internal::BoolLit>(); }
inline auto bval(bool x) { return Internal::ConstLit<Internal::BoolLit>(x); }
inline auto bval(bool* binder) {
  return Internal::ConstLit<Internal::BoolLit>(binder);
}
inline auto bval(Literal* binder) {
  return Internal::ConstLit<Internal::BoolLit>(binder);
}
inline auto bval(Const** binder) {
  return Internal::ConstLit<Internal::BoolLit>(binder);
}

inline auto i32() { return Internal::ConstLit<Internal::I32Lit>(); }
// Use int rather than int32_t to disambiguate literal 0, which otherwise could
// be resolved to either the int32_t overload or any of the pointer overloads.
inline auto i32(int x) {
  return Internal::ConstLit<Internal::I32Lit>(int32_t(x));
}
inline auto i32(int32_t* binder) {
  return Internal::ConstLit<Internal::I32Lit>(binder);
}
inline auto i32(Literal* binder) {
  return Internal::ConstLit<Internal::I32Lit>(binder);
}
inline auto i32(Const** binder) {
  return Internal::ConstLit<Internal::I32Lit>(binder);
}

inline auto i64() { return Internal::ConstLit<Internal::I64Lit>(); }
inline auto i64(int64_t x) { return Internal::ConstLit<Internal::I64Lit>(x); }
// Disambiguate literal 0, which could otherwise be interpreted as a pointer
inline auto i64(int x) { return i64(int64_t(x)); }
inline auto i64(int64_t* binder) {
  return Internal::ConstLit<Internal::I64Lit>(binder);
}
inline auto i64(Literal* binder) {
  return Internal::ConstLit<Internal::I64Lit>(binder);
}
inline auto i64(Const** binder) {
  return Internal::ConstLit<Internal::I64Lit>(binder);
}

inline auto f32() { return Internal::ConstLit<Internal::F32Lit>(); }
inline auto f32(float x) { return Internal::ConstLit<Internal::F32Lit>(x); }
// Disambiguate literal 0, which could otherwise be interpreted as a pointer
inline auto f32(int x) { return f32(float(x)); }
inline auto f32(float* binder) {
  return Internal::ConstLit<Internal::F32Lit>(binder);
}
inline auto f32(Literal* binder) {
  return Internal::ConstLit<Internal::F32Lit>(binder);
}
inline auto f32(Const** binder) {
  return Internal::ConstLit<Internal::F32Lit>(binder);
}

inline auto f64() { return Internal::ConstLit<Internal::F64Lit>(); }
inline auto f64(double x) { return Internal::ConstLit<Internal::F64Lit>(x); }
// Disambiguate literal 0, which could otherwise be interpreted as a pointer
inline auto f64(int x) { return f64(double(x)); }
inline auto f64(double* binder) {
  return Internal::ConstLit<Internal::F64Lit>(binder);
}
inline auto f64(Literal* binder) {
  return Internal::ConstLit<Internal::F64Lit>(binder);
}
inline auto f64(Const** binder) {
  return Internal::ConstLit<Internal::F64Lit>(binder);
}

inline auto ival() { return Internal::ConstLit<Internal::IntLit>(); }
inline auto ival(int64_t x) { return Internal::ConstLit<Internal::IntLit>(x); }
// Disambiguate literal 0, which could otherwise be interpreted as a pointer
inline auto ival(int x) { return ival(int64_t(x)); }
inline auto ival(int64_t* binder) {
  return Internal::ConstLit<Internal::IntLit>(binder);
}
inline auto ival(Literal* binder) {
  return Internal::ConstLit<Internal::IntLit>(binder);
}
inline auto ival(Const** binder) {
  return Internal::ConstLit<Internal::IntLit>(binder);
}
inline auto ival(Literal* binder, int64_t x) {
  return Internal::ConstLit<Internal::IntLit>(binder, x);
}
inline auto ival(Const** binder, int64_t x) {
  return Internal::ConstLit<Internal::IntLit>(binder, x);
}

inline auto fval() { return Internal::ConstLit<Internal::FloatLit>(); }
inline auto fval(double x) { return Internal::ConstLit<Internal::FloatLit>(x); }
// Disambiguate literal 0, which could otherwise be interpreted as a pointer
inline auto fval(int x) { return fval(double(x)); }
inline auto fval(double* binder) {
  return Internal::ConstLit<Internal::FloatLit>(binder);
}
inline auto fval(Literal* binder) {
  return Internal::ConstLit<Internal::FloatLit>(binder);
}
inline auto fval(Const** binder) {
  return Internal::ConstLit<Internal::FloatLit>(binder);
}
inline auto fval(Literal* binder, double x) {
  return Internal::ConstLit<Internal::FloatLit>(binder, x);
}
inline auto fval(Const** binder, double x) {
  return Internal::ConstLit<Internal::FloatLit>(binder, x);
}

inline auto constant() {
  return Internal::makeMatcher<Const*>(nullptr, Internal::Any<Literal>());
}
inline auto constant(int x) {
  return Internal::makeMatcher<Const*>(nullptr, Internal::NumberLit(x));
}
inline auto constant(Literal* binder) {
  return Internal::makeMatcher<Const*>(nullptr, Internal::Any(binder));
}
inline auto constant(Const** binder) {
  return Internal::makeMatcher<Const*>(binder, Internal::Any<Literal>());
}
inline auto constant(Literal* binder, int32_t x) {
  return Internal::makeMatcher<Const*>(nullptr, Internal::NumberLit(binder, x));
}
inline auto constant(Const** binder, int32_t x) {
  return Internal::makeMatcher<Const*>(binder, Internal::NumberLit(x));
}

inline auto any() { return Internal::Any<Expression*>(); }
inline auto any(Expression** binder) { return Internal::Any(binder); }

template<class S> inline auto unary(S s) {
  return Internal::makeMatcher<Unary*>(
    nullptr, Internal::Any<UnaryOp>(), std::move(s));
}
template<class S> inline auto unary(Unary** binder, S s) {
  return Internal::makeMatcher<Unary*>(
    binder, Internal::Any<UnaryOp>(), std::move(s));
}
template<class S> inline auto unary(UnaryOp* binder, S s) {
  return Internal::makeMatcher<Unary*>(
    nullptr, Internal::Any(binder), std::move(s));
}
template<class S> inline auto unary(Unary** binder, UnaryOp op, S s) {
  return Internal::makeMatcher<Internal::UnaryOpKindT>(
    binder, op, std::move(s));
}
template<class S> inline auto unary(Unary** binder, Abstract::Op op, S s) {
  return Internal::makeMatcher<Internal::AbstractUnaryOpKind>(
    binder, op, std::move(s));
}
template<class S> inline auto unary(UnaryOp op, S s) {
  return unary(nullptr, op, std::move(s));
}
template<class S> inline auto unary(Abstract::Op op, S s) {
  return unary(nullptr, op, std::move(s));
}

template<class S1, class S2> inline auto binary(S1 s1, S2 s2) {
  return Internal::makeMatcher<Binary*>(
    nullptr, Internal::Any<BinaryOp>(), std::move(s1), std::move(s2));
}
template<class S1, class S2> inline auto binary(Binary** binder, S1 s1, S2 s2) {
  return Internal::makeMatcher<Binary*>(
    binder, Internal::Any<BinaryOp>(), std::move(s1), std::move(s2));
}
template<class S1, class S2>
inline auto binary(BinaryOp* binder, S1 s1, S2 s2) {
  return Internal::makeMatcher<Binary*>(
    nullptr, Internal::Any(binder), std::move(s1), std::move(s2));
}
template<class S1, class S2>
inline auto binary(Binary** binder, BinaryOp op, S1 s1, S2 s2) {
  return Internal::makeMatcher<Internal::BinaryOpKindT>(
    binder, op, std::move(s1), std::move(s2));
}
template<class S1, class S2>
inline auto binary(Binary** binder, Abstract::Op op, S1 s1, S2 s2) {
  return Internal::makeMatcher<Internal::AbstractBinaryOpKind>(
    binder, op, std::move(s1), std::move(s2));
}
template<class S1, class S2> inline auto binary(BinaryOp op, S1 s1, S2 s2) {
  return binary(nullptr, op, std::move(s1), std::move(s2));
}
template<class S1, class S2> inline auto binary(Abstract::Op op, S1 s1, S2 s2) {
  return binary(nullptr, op, std::move(s1), std::move(s2));
}

template<class S1, class S2, class S3>
inline auto select(Select** binder, S1 s1, S2 s2, S3 s3) {
  return Internal::makeMatcher<Select*>(
    binder, std::move(s1), std::move(s2), std::move(s3));
}
template<class S1, class S2, class S3> inline auto select(S1 s1, S2 s2, S3 s3) {
  return select(nullptr, std::move(s1), std::move(s2), std::move(s3));
}

inline auto local() {
  return Internal::makeMatcher<LocalGet*>(nullptr, Internal::Any<Index>());
}
inline auto local(Index* binder) {
  return Internal::makeMatcher<LocalGet*>(nullptr, Internal::Any(binder));
}
inline auto local(LocalGet** binder) {
  return Internal::makeMatcher<LocalGet*>(binder, Internal::Any<Index>());
}

template<class S1, class S2> inline auto if_(S1 s1, S2 s2) {
  return Internal::makeMatcher<Internal::IfKind>(
    nullptr, std::move(s1), std::move(s2));
}
template<class S1, class S2> inline auto if_(If** binder, S1 s1, S2 s2) {
  return Internal::makeMatcher<Internal::IfKind>(
    binder, std::move(s1), std::move(s2));
}
template<class S1, class S2, class S3> inline auto if_(S1 s1, S2 s2, S3 s3) {
  return Internal::makeMatcher<Internal::IfElseKind>(
    nullptr, std::move(s1), std::move(s2), std::move(s3));
}
template<class S1, class S2, class S3>
inline auto if_(If** binder, S1 s1, S2 s2, S3 s3) {
  return Internal::makeMatcher<Internal::IfElseKind>(
    binder, std::move(s1), std::move(s2), std::move(s3));
}

template<class S> inline auto refIsNull(RefIsNull** binder, S s) {
  return Internal::makeMatcher<RefIsNull*>(binder, std::move(s));
}
template<class S> inline auto refIsNull(S s) {
  return refIsNull(nullptr, std::move(s));
}

template<class S> inline auto refTest(S s) {
  return Internal::makeMatcher<RefTest*>(
    nullptr, Internal::Any<Type>(), std::move(s));
}
template<class S> inline auto refTest(RefTest** binder, S s) {
  return Internal::makeMatcher<RefTest*>(
    binder, Internal::Any<Type>(), std::move(s));
}
template<class S> inline auto refTest(RefTest** binder, Type* typeBinder, S s) {
  return Internal::makeMatcher<RefTest*>(
    binder, Internal::Any(typeBinder), std::move(s));
}
template<class S> inline auto refTest(RefTest** binder, Type type, S s) {
  return Internal::makeMatcher<RefTest*>(
    binder, Internal::Exact(type), std::move(s));
}
template<class S> inline auto refTest(Type* binder, S s) {
  return refTest(nullptr, binder, std::move(s));
}
template<class S> inline auto refTest(Type type, S s) {
  return refTest(nullptr, type, std::move(s));
}

} // namespace wasm::Match

#endif // wasm_ir_match_h
