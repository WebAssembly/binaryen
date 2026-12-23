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

#include "ir/runtime-memory.h"
#include "fp16.h"
#include "interpreter/exception.h"
#include "ir/memory-utils.h"
#include "support/bits.h"
#include "support/stdckdint.h"
#include <algorithm>
#include <bit>
#include <cstring>
#include <iostream>
#include <limits>

namespace wasm {

bool RuntimeMemory::isSubType(const Memory& other) const {
  Memory current = memoryDefinition;
  current.initial = size();
  return MemoryUtils::isSubType(current, other);
}

RealRuntimeMemory::RealRuntimeMemory(Memory memory)
  : RuntimeMemory(std::move(memory)), numPages(memoryDefinition.initial) {
  // Compute the initial size in bytes carefully: the byte size of a maximal
  // memory64 (2^48 pages of 64KiB) does not fit in 64 bits. If we let it wrap,
  // instantiation would "succeed" with an empty buffer and every later access
  // would spuriously trap as out of bounds.
  uint64_t bytes = uint64_t(memoryDefinition.initial)
                   << memoryDefinition.pageSizeLog2;
  if ((bytes >> memoryDefinition.pageSizeLog2) !=
        uint64_t(memoryDefinition.initial) ||
      bytes > MaxMemorySize) {
    hostLimit("memory too large");
  }
  try {
    resize(bytes);
  } catch (const std::exception&) {
    // bad_alloc or length_error from the underlying vector: the memory is
    // representable but too large to actually allocate.
    hostLimit("memory too large");
  }
}

RealRuntimeMemory::RealRuntimeMemory(Memory memory, LazyInit)
  : RuntimeMemory(std::move(memory)), numPages(memoryDefinition.initial) {}

void RealRuntimeMemory::trap(std::string_view reason) const {
  // Print so lit tests can check this.
  std::cout << "[trap " << reason << "]\n";
  throw TrapException{};
}

void RealRuntimeMemory::hostLimit(std::string_view reason) const {
  std::cout << "[host limit " << reason << "]\n";
  throw HostLimitException{};
}

void RealRuntimeMemory::checkAtomicAddress(Address finalAddr,
                                           uint8_t byteCount) const {
  // Unaligned atomics trap.
  if (byteCount > 1) {
    if (finalAddr & (byteCount - 1)) {
      trap("unaligned atomic operation");
    }
  }
}

Literal RealRuntimeMemory::load(Address addr,
                                Address offset,
                                uint8_t byteCount,
                                MemoryOrder order,
                                Type type,
                                bool signed_) const {
  Address final = validateAddress(addr, offset, byteCount);
  if (order != MemoryOrder::Unordered) {
    checkAtomicAddress(final, byteCount);
  }
  ensureCapacity(final + byteCount);
  switch (type.getBasic()) {
    case Type::i32: {
      switch (byteCount) {
        case 1:
          return signed_
                   ? Literal((int32_t)Bits::readLE<int8_t>(&memory[final]))
                   : Literal((int32_t)Bits::readLE<uint8_t>(&memory[final]));
        case 2:
          return signed_
                   ? Literal((int32_t)Bits::readLE<int16_t>(&memory[final]))
                   : Literal((int32_t)Bits::readLE<uint16_t>(&memory[final]));
        case 4:
          return Literal((int32_t)Bits::readLE<int32_t>(&memory[final]));
        default:
          WASM_UNREACHABLE("invalid size");
      }
    }
    case Type::i64: {
      switch (byteCount) {
        case 1:
          return signed_
                   ? Literal((int64_t)Bits::readLE<int8_t>(&memory[final]))
                   : Literal((int64_t)Bits::readLE<uint8_t>(&memory[final]));
        case 2:
          return signed_
                   ? Literal((int64_t)Bits::readLE<int16_t>(&memory[final]))
                   : Literal((int64_t)Bits::readLE<uint16_t>(&memory[final]));
        case 4:
          return signed_
                   ? Literal((int64_t)Bits::readLE<int32_t>(&memory[final]))
                   : Literal((int64_t)Bits::readLE<uint32_t>(&memory[final]));
        case 8:
          return Literal((int64_t)Bits::readLE<int64_t>(&memory[final]));
        default:
          WASM_UNREACHABLE("invalid size");
      }
    }
    case Type::f32: {
      switch (byteCount) {
        case 2:
          return Literal(std::bit_cast<int32_t>(fp16_ieee_to_fp32_value(
                           Bits::readLE<uint16_t>(&memory[final]))))
            .castToF32();
        case 4:
          return Literal(Bits::readLE<uint32_t>(&memory[final])).castToF32();
        default:
          WASM_UNREACHABLE("invalid size");
      }
    }
    case Type::f64:
      return Literal(Bits::readLE<uint64_t>(&memory[final])).castToF64();
    case Type::v128:
      return Literal(
        Bits::readLE<std::array<uint8_t, 16>>(&memory[final]).data());
    default:
      WASM_UNREACHABLE("unexpected type");
  }
}

void RealRuntimeMemory::store(Address addr,
                              Address offset,
                              uint8_t byteCount,
                              MemoryOrder order,
                              Literal value) {
  Address final = validateAddress(addr, offset, byteCount);
  if (order != MemoryOrder::Unordered) {
    checkAtomicAddress(final, byteCount);
  }
  ensureCapacity(final + byteCount);
  switch (value.type.getBasic()) {
    case Type::i32: {
      switch (byteCount) {
        case 1:
          Bits::writeLE<int8_t>(value.geti32(), &memory[final]);
          break;
        case 2:
          Bits::writeLE<int16_t>(value.geti32(), &memory[final]);
          break;
        case 4:
          Bits::writeLE<int32_t>(value.geti32(), &memory[final]);
          break;
        default:
          WASM_UNREACHABLE("invalid store size");
      }
      break;
    }
    case Type::i64: {
      switch (byteCount) {
        case 1:
          Bits::writeLE<int8_t>(value.geti64(), &memory[final]);
          break;
        case 2:
          Bits::writeLE<int16_t>(value.geti64(), &memory[final]);
          break;
        case 4:
          Bits::writeLE<int32_t>(value.geti64(), &memory[final]);
          break;
        case 8:
          Bits::writeLE<int64_t>(value.geti64(), &memory[final]);
          break;
        default:
          WASM_UNREACHABLE("invalid store size");
      }
      break;
    }
    case Type::f32: {
      switch (byteCount) {
        case 2: {
          float f32 = std::bit_cast<float>(value.reinterpreti32());
          Bits::writeLE<uint16_t>(fp16_ieee_from_fp32_value(f32),
                                  &memory[final]);
          break;
        }
        case 4:
          Bits::writeLE<int32_t>(value.reinterpreti32(), &memory[final]);
          break;
        default:
          WASM_UNREACHABLE("invalid store size");
      }
      break;
    }
    case Type::f64:
      Bits::writeLE<int64_t>(value.reinterpreti64(), &memory[final]);
      break;
    case Type::v128:
      Bits::writeLE<std::array<uint8_t, 16>>(value.getv128(), &memory[final]);
      break;
    default:
      WASM_UNREACHABLE("unexpected type");
  }
}

std::optional<Address> RealRuntimeMemory::grow(Address delta) {
  uint64_t maxAddr = memoryDefinition.is64()
                       ? std::numeric_limits<uint64_t>::max()
                       : std::numeric_limits<uint32_t>::max();
  Address::address64_t pageSizeLog2 = memoryDefinition.pageSizeLog2;
  if (delta > (maxAddr >> pageSizeLog2)) {
    // Impossible to grow this much.
    return std::nullopt;
  }
  Address newPages;
  if (std::ckd_add(&newPages.addr, numPages.addr, delta.addr)) {
    return std::nullopt;
  }
  if (newPages > memoryDefinition.max) {
    return std::nullopt;
  }
  uint64_t maxPages = memoryDefinition.is64() ? memoryDefinition.maxSize64()
                                              : memoryDefinition.maxSize32();
  if (newPages > maxPages) {
    return std::nullopt;
  }
  uint64_t newSizeBytes;
  if (std::ckd_mul(
        &newSizeBytes, uint64_t(newPages), memoryDefinition.pageSize()) ||
      newSizeBytes > MaxMemorySize) {
    // According to the spec, this should return -1. However, that kind of
    // non-deterministic graceful failure causes false positives when doing
    // differential fuzzing between implementations that vary in their ability
    // to do the grow. To avoid those false positives in the fuzzer, we fail
    // with an exceeded host limit here.
    hostLimit("memory too large");
  }
  Address oldPages = numPages;
  try {
    resize(newSizeBytes);
  } catch (const std::exception&) {
    hostLimit("memory too large");
  }
  numPages = newPages;
  return oldPages;
}

void RealRuntimeMemory::init(Address dest,
                             Address src,
                             Address byteCount,
                             std::span<const char> data) {
  if (src > data.size() || byteCount > data.size() - src) {
    trap("out of bounds segment access in memory.init");
  }
  Address final = validateAddress(dest, 0, byteCount);
  if (byteCount > 0) {
    ensureCapacity(final + byteCount);
    std::memcpy(memory.data() + final, data.data() + src, byteCount);
  }
}

void RealRuntimeMemory::copy(Address dest,
                             Address src,
                             Address byteCount,
                             const RuntimeMemory* srcMemory) {
  Address finalDest = validateAddress(dest, 0, byteCount);
  if (srcMemory == this) {
    Address finalSrc = validateAddress(src, 0, byteCount);
    if (byteCount > 0) {
      ensureCapacity(std::max(finalDest, finalSrc) + byteCount);
      std::memmove(
        memory.data() + finalDest, memory.data() + finalSrc, byteCount);
    }
  } else {
    // Validate source bounds before growing destination capacity.
    srcMemory->validateAddress(src, 0, byteCount);
    if (byteCount > 0) {
      ensureCapacity(finalDest + byteCount);
      srcMemory->copyTo(memory.data() + finalDest, src, byteCount);
    }
  }
}

void RealRuntimeMemory::fill(Address dest, uint8_t value, Address byteCount) {
  Address final = validateAddress(dest, 0, byteCount);
  if (byteCount > 0) {
    ensureCapacity(final + byteCount);
    std::memset(memory.data() + final, value, byteCount);
  }
}

void RealRuntimeMemory::copyTo(char* dest,
                               Address src,
                               Address byteCount) const {
  Address finalSrc = validateAddress(src, 0, byteCount);
  if (byteCount > 0 && dest) {
    ensureCapacity(finalSrc + byteCount);
    std::memcpy(dest, memory.data() + finalSrc, byteCount);
  }
}

Address RealRuntimeMemory::validateAddress(Address addr,
                                           Address offset,
                                           Address byteCount) const {
  uint64_t memorySizeBytes;
  if (std::ckd_mul(
        &memorySizeBytes, uint64_t(numPages), memoryDefinition.pageSize())) {
    // Memory is >= 2^64 bytes (e.g. max memory64). Any non-overflowing
    // addr + offset + byteCount is in bounds.
    uint64_t finalAddr;
    if (std::ckd_add(&finalAddr, uint64_t(addr), uint64_t(offset))) {
      trap("out of bounds memory access");
    }
    uint64_t end;
    if (std::ckd_add(&end, finalAddr, uint64_t(byteCount))) {
      trap("out of bounds memory access");
    }
    return finalAddr;
  }

  if (offset > memorySizeBytes || addr > memorySizeBytes - offset) {
    trap("out of bounds memory access");
  }
  uint64_t finalAddr = uint64_t(addr) + uint64_t(offset);
  if (byteCount > memorySizeBytes - finalAddr) {
    trap("out of bounds memory access");
  }
  return finalAddr;
}

void RealRuntimeMemory::resize(size_t newSize) {
  // Ensure the smallest allocation is large enough that most allocators
  // will provide page-aligned storage. This hopefully allows the
  // interpreter's memory to be as aligned as the memory being simulated,
  // ensuring that the performance doesn't needlessly degrade.
  //
  // The code is optimistic this will work until WG21's p0035r0 happens.
  const size_t minSize = 1 << 12;
  size_t oldAllocatedSize = memory.size();
  size_t newAllocatedSize = std::max(minSize, newSize);
  if (newAllocatedSize > oldAllocatedSize) {
    memory.resize(newAllocatedSize, 0);
  }
  if (newSize < oldAllocatedSize && newSize < minSize) {
    std::memset(&memory[newSize], 0, minSize - newSize);
  }
}

} // namespace wasm
