/*
 * Copyright 2015 WebAssembly Community Group participants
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

#ifndef wasm_support_bits_h
#define wasm_support_bits_h

#include <array>
#include <bit>
#include <climits>
#include <concepts>
#include <cstdint>
#include <cstring>
#include <type_traits>

// Portable bit functions.

namespace wasm::Bits {

uint32_t bitReverse(uint32_t);

bool isPowerOf2InvertibleFloat(float);
bool isPowerOf2InvertibleFloat(double);

uint32_t log2(uint32_t v);
uint32_t pow2(uint32_t v);

namespace detail {

template<typename T> inline constexpr bool is_byte_array_v = false;
template<size_t N>
inline constexpr bool is_byte_array_v<std::array<uint8_t, N>> = true;

} // namespace detail

template<typename T>
  requires detail::is_byte_array_v<T>
void writeLE(T val, void* ptr) {
  memcpy(ptr, val.data(), sizeof(T));
}

template<std::integral T> void writeLE(T val, void* ptr) {
  if constexpr (std::endian::native == std::endian::little) {
    memcpy(ptr, &val, sizeof(T));
  } else {
    auto v = std::make_unsigned_t<T>(val);
    unsigned char* buf = reinterpret_cast<unsigned char*>(ptr);
#pragma GCC unroll 10
    for (size_t i = 0; i < sizeof(T); ++i) {
      buf[i] = v >> (CHAR_BIT * i);
    }
  }
}

template<typename T>
  requires detail::is_byte_array_v<T>
T readLE(const void* ptr) {
  T v;
  memcpy(v.data(), ptr, sizeof(T));
  return v;
}

template<std::integral T> T readLE(const void* ptr) {
  if constexpr (std::endian::native == std::endian::little) {
    T v;
    memcpy(&v, ptr, sizeof(T));
    return v;
  } else {
    using TU = std::make_unsigned_t<T>;
    TU v = 0;
    const unsigned char* buf = reinterpret_cast<const unsigned char*>(ptr);
#pragma GCC unroll 10
    for (size_t i = 0; i < sizeof(T); ++i) {
      v += (TU)buf[i] << (CHAR_BIT * i);
    }
    return v;
  }
}

} // namespace wasm::Bits

#endif // wasm_support_bits_h
