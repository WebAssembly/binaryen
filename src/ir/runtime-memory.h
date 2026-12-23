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

#ifndef wasm_ir_runtime_memory_h
#define wasm_ir_runtime_memory_h

#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "literal.h"
#include "wasm.h"

namespace wasm {

// Runtime representation of a linear memory for interpreting use cases e.g.
// wasm-interpreter.h. Throws TrapException on out-of-bounds or unaligned
// atomic accesses, and HostLimitException when exceeding host limits.
class RuntimeMemory {
public:
  virtual ~RuntimeMemory() = default;

  virtual Literal load(Address addr,
                       Address offset,
                       uint8_t byteCount,
                       MemoryOrder order,
                       Type type,
                       bool signed_) const = 0;

  virtual void store(Address addr,
                     Address offset,
                     uint8_t byteCount,
                     MemoryOrder order,
                     Literal value) = 0;

  // Returns the previous size in pages on success, or nullopt if growing
  // fails due to spec limits.
  [[nodiscard]] virtual std::optional<Address> grow(Address delta) = 0;

  // Returns the current size in pages.
  virtual Address size() const = 0;

  virtual void init(Address dest,
                    Address src,
                    Address byteCount,
                    std::span<const char> data) = 0;

  virtual void copy(Address dest,
                    Address src,
                    Address byteCount,
                    const RuntimeMemory* srcMemory) = 0;

  virtual void fill(Address dest, uint8_t value, Address byteCount) = 0;

  virtual void copyTo(char* dest, Address src, Address byteCount) const = 0;

  virtual Address
  validateAddress(Address addr, Address offset, Address byteCount) const = 0;

  // True iff this is a subtype of the definition `other`. i.e. This memory can
  // be imported with the definition of `other`.
  virtual bool isSubType(const Memory& other) const;

  const Memory* getDefinition() const { return &memoryDefinition; }

protected:
  RuntimeMemory(Memory memory) : memoryDefinition(std::move(memory)) {}

  const Memory memoryDefinition;
};

class RealRuntimeMemory : public RuntimeMemory {
public:
  // Apply a reasonable limit on memory size, 1 GiB, to avoid DOS on the
  // interpreter.
  static constexpr uint64_t MaxMemorySize = 1024 * 1024 * 1024;

  explicit RealRuntimeMemory(Memory memory);

  RealRuntimeMemory(const RealRuntimeMemory&) = delete;
  RealRuntimeMemory& operator=(const RealRuntimeMemory&) = delete;

  Literal load(Address addr,
               Address offset,
               uint8_t byteCount,
               MemoryOrder order,
               Type type,
               bool signed_) const override;

  void store(Address addr,
             Address offset,
             uint8_t byteCount,
             MemoryOrder order,
             Literal value) override;

  [[nodiscard]] std::optional<Address> grow(Address delta) override;

  Address size() const override { return numPages; }

  void init(Address dest,
            Address src,
            Address byteCount,
            std::span<const char> data) override;

  void copy(Address dest,
            Address src,
            Address byteCount,
            const RuntimeMemory* srcMemory) override;

  void fill(Address dest, uint8_t value, Address byteCount) override;

  void copyTo(char* dest, Address src, Address byteCount) const override;

  Address validateAddress(Address addr,
                          Address offset,
                          Address byteCount) const override;

protected:
  struct LazyInit {};

  // Initializes `numPages` without eagerly allocating the backing buffer.
  RealRuntimeMemory(Memory memory, LazyInit);

  [[noreturn]] virtual void trap(std::string_view reason) const;
  [[noreturn]] virtual void hostLimit(std::string_view reason) const;

  // Called before reading or writing `[0, end)` in `memory`. No-op in
  // RealRuntimeMemory since the buffer is eagerly allocated.
  virtual void ensureCapacity(Address end) const {}

  void resize(size_t newSize);

  // Use char because it doesn't run afoul of aliasing rules.
  mutable std::vector<char> memory;
  Address numPages = 0;

private:
  void checkAtomicAddress(Address finalAddr, uint8_t byteCount) const;
};

} // namespace wasm

#endif // wasm_ir_runtime_memory_h
