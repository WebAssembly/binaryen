/*
 * Copyright 2024 WebAssembly Community Group participants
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

#ifndef wasm_source_map_h
#define wasm_source_map_h

#include <optional>
#include <ostream>
#include <utility>
#include <vector>

#include "support/json.h"
#include "wasm.h"

namespace wasm {

using SourceMapLocations =
  std::vector<std::pair<size_t, const Function::DebugLocations*>>;

struct MapParseException {
  std::string errorText;
  MapParseException(std::string errorText) : errorText(errorText) {};
  MapParseException(json::JsonParseException ex) : errorText(ex.errorText) {};
  void dump(std::ostream& o) const;
};

class SourceMapReader {
  std::vector<char>& buffer;
  std::string_view mappings;

  // Current position in the source map buffer.
  size_t pos = 0;

  // The location in the binary the next debug location will correspond to. 0
  // iff there are no more debug locations.
  size_t location = 0;

  // The file index, line, column, and symbol index the next debug location will
  // be offset from.
  uint32_t file = 0;
  uint32_t line = 1;
  uint32_t col = 0;
  uint32_t symbol = 0;

  // Array sizes for bounds checking VLQ-decoded indices.
  uint32_t numFiles = 0;
  uint32_t numSymbols = 0;

  // Whether the last read record had position and symbol information.
  bool hasInfo = false;
  bool hasSymbol = false;

  // The source position of a call site that was inlined to produce a
  // GeneratedRange.
  struct CallSitePos {
    uint32_t file = 0;
    uint32_t line = 1;
    uint32_t col = 0;
  };

  // A decoded GeneratedRange entry from the source map's "ranges" field.
  struct DecodedRange {
    size_t startOffset = 0;
    size_t endOffset = 0;
    std::optional<uint32_t> symbol;
    std::optional<CallSitePos> callSite;
    std::vector<DecodedRange> children;
  };

  std::vector<DecodedRange> rootRanges;

public:
  SourceMapReader(std::vector<char>& buffer) : buffer(buffer) {}

  void parse(Module& wasm);

  Function::DebugLocations readDebugLocationAt(size_t currLocation);

  // Do not reuse debug info across function boundaries.
  void finishFunction() { hasInfo = false; }

private:
  char peek() {
    if (pos == mappings.size()) {
      return '"';
    } else if (pos > mappings.size()) {
      throw MapParseException("unexpected end of source map");
    }
    return mappings[pos];
  }

  char get() {
    char c = peek();
    ++pos;
    return c;
  }

  int32_t readBase64VLQ();
  static uint32_t readBase64VLQUnsigned(std::string_view str, size_t& p);
  static int32_t readBase64VLQSigned(std::string_view str, size_t& p);
};

namespace SourceMapWriter {

// Writes the Base64 VLQ "mappings" entries (without surrounding quotes).
void writeMappings(std::ostream& out, const SourceMapLocations& locations);

// If any entry in `locations` has inlined frames, writes the ECMA-426 Scopes
// proposal `"scopes"` and `"ranges"` JSON fields (each prefixed with `,`).
void writeScopesAndRanges(std::ostream& out,
                          const SourceMapLocations& locations,
                          const std::vector<size_t>& functionEndOffsets,
                          size_t numFiles);

} // namespace SourceMapWriter

} // namespace wasm

#endif // wasm_source_map_h
