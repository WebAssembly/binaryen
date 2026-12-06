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

#include "source-map.h"
#include "support/colors.h"
#include "support/json.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <map>
#include <tuple>
#include <variant>

namespace wasm {

namespace {

void accumulatePosition(uint32_t& lineAcc,
                        uint32_t& colAcc,
                        uint32_t lineInc,
                        uint32_t colInc) {
  lineAcc += lineInc;
  if (lineInc == 0) {
    colAcc += colInc;
  } else {
    colAcc = colInc;
  }
}

std::optional<uint32_t>
accumulateIndex(int64_t& acc, int32_t inc, size_t numNames) {
  acc += inc;
  if (acc < 0) {
    acc = 0;
  }
  if (uint64_t(acc) >= numNames) {
    return std::nullopt;
  }
  return uint32_t(acc);
}

} // anonymous namespace

std::vector<char> defaultEmptySourceMap;

void MapParseException::dump(std::ostream& o) const {
  Colors::magenta(o);
  o << "[";
  Colors::red(o);
  o << "map parse exception: ";
  Colors::green(o);
  o << errorText;
  Colors::magenta(o);
  o << "]";
  Colors::normal(o);
}

void SourceMapReader::parse(Module& wasm) {
  if (buffer.empty()) {
    return;
  }
  json::Value json;
  try {
    json.parse(buffer.data(), json::Value::ASCII);
  } catch (json::JsonParseException jx) {
    throw MapParseException(jx);
  }
  if (!json.isObject()) {
    throw MapParseException("Source map is not valid JSON");
  }
  if (!(json.has("version") && json["version"]->isNumber() &&
        json["version"]->getInteger() == 3)) {
    throw MapParseException("Source map version missing or is not 3");
  }
  if (!(json.has("sources") && json["sources"]->isArray())) {
    throw MapParseException("Source map sources missing or not an array");
  }
  json::Ref s = json["sources"];
  for (size_t i = 0; i < s->size(); i++) {
    json::Ref v = s[i];
    if (!(s[i]->isString())) {
      throw MapParseException("Source map sources contains non-string");
    }
    wasm.debugInfoFileNames.emplace_back(v->getString());
  }

  if (json.has("sourcesContent")) {
    json::Ref sc = json["sourcesContent"];
    if (!sc->isArray()) {
      throw MapParseException("Source map sourcesContent is not an array");
    }
    for (size_t i = 0; i < sc->size(); i++) {
      wasm.debugInfoSourcesContent.emplace_back(sc[i]->getString());
    }
  }

  if (json.has("names")) {
    json::Ref n = json["names"];
    if (!n->isArray()) {
      throw MapParseException("Source map names is not an array");
    }
    for (size_t i = 0; i < n->size(); i++) {
      json::Ref v = n[i];
      if (!v->isString()) {
        throw MapParseException("Source map names contains non-string");
      }
      wasm.debugInfoSymbolNames.emplace_back(v->getString());
    }
  }

  if (json.has("sourceRoot")) {
    json::Ref sr = json["sourceRoot"];
    if (!sr->isString()) {
      throw MapParseException("Source map sourceRoot is not a string");
    }
    wasm.debugInfoSourceRoot = sr->getString();
  }

  if (json.has("file")) {
    json::Ref f = json["file"];
    if (!f->isString()) {
      throw MapParseException("Source map file is not a string");
    }
    wasm.debugInfoFile = f->getString();
  }

  if (!json.has("mappings")) {
    throw MapParseException("Source map mappings missing");
  }
  json::Ref m = json["mappings"];
  if (!m->isString()) {
    throw MapParseException("Source map mappings is not a string");
  }

  // Flattened pre-order OriginalScope entries per source file, used locally
  // while decoding "ranges" to resolve scope names and relative call sites.
  struct ParsedScope {
    uint32_t line = 1;
    uint32_t col = 0;
    std::optional<uint32_t> symbol;
  };
  std::vector<std::vector<ParsedScope>> parsedScopes;

  if (json.has("scopes")) {
    json::Ref sc = json["scopes"];
    if (!sc->isArray()) {
      throw MapParseException("Source map scopes is not an array");
    }
    size_t numScopes = sc->size();
    parsedScopes.resize(numScopes);
    for (size_t i = 0; i < numScopes; i++) {
      json::Ref v = sc[i];
      if (v->isNull()) {
        continue;
      }
      if (!v->isString()) {
        throw MapParseException("Source map scopes contains non-string");
      }
      std::string_view scopeStr = v->getString();
      size_t openDepth = 0;
      uint32_t scopeLine = 0;
      uint32_t scopeCol = 0;
      int64_t scopeNameIndex = 0;
      int64_t scopeKindIndex = 0;
      size_t p = 0;
      while (p < scopeStr.size()) {
        if (scopeStr[p] == ',') {
          ++p;
          continue;
        }
        uint32_t tag = readBase64VLQUnsigned(scopeStr, p);
        if (tag == 1) { // 'B': OriginalScopeStart
          uint32_t flags = readBase64VLQUnsigned(scopeStr, p);
          uint32_t relLine = readBase64VLQUnsigned(scopeStr, p);
          uint32_t relCol = readBase64VLQUnsigned(scopeStr, p);
          accumulatePosition(scopeLine, scopeCol, relLine, relCol);
          ParsedScope scope;
          scope.line = scopeLine + 1;
          scope.col = scopeCol;
          if (flags & 0x1) {
            int32_t relName = readBase64VLQSigned(scopeStr, p);
            scope.symbol = accumulateIndex(
              scopeNameIndex, relName, wasm.debugInfoSymbolNames.size());
          }
          if (flags & 0x2) {
            int32_t relKind = readBase64VLQSigned(scopeStr, p);
            accumulateIndex(
              scopeKindIndex, relKind, wasm.debugInfoSymbolNames.size());
          }
          while (p < scopeStr.size() && scopeStr[p] != ',') {
            readBase64VLQUnsigned(scopeStr, p);
          }
          parsedScopes[i].push_back(scope);
          ++openDepth;
        } else if (tag == 2) { // 'C': OriginalScopeEnd
          uint32_t relLine = readBase64VLQUnsigned(scopeStr, p);
          uint32_t relCol = readBase64VLQUnsigned(scopeStr, p);
          accumulatePosition(scopeLine, scopeCol, relLine, relCol);
          while (p < scopeStr.size() && scopeStr[p] != ',') {
            readBase64VLQUnsigned(scopeStr, p);
          }
          if (openDepth == 0) {
            throw MapParseException("Unexpected OriginalScopeEnd in scopes");
          }
          --openDepth;
        } else {
          // OriginalScopeVariables ('D' = 3), VendorExtensionItem ('V' = 21),
          // or InvalidScopeItem: ignore.
          while (p < scopeStr.size() && scopeStr[p] != ',') {
            readBase64VLQUnsigned(scopeStr, p);
          }
        }
        if (p < scopeStr.size()) {
          if (scopeStr[p] != ',') {
            throw MapParseException("Expected delimiter in scopes");
          }
          ++p;
        }
      }
      if (openDepth != 0) {
        throw MapParseException("Unclosed scope in scopes");
      }
    }
  }

  if (json.has("ranges")) {
    json::Ref rg = json["ranges"];
    std::vector<std::string_view> rangeSegments;
    if (rg->isArray()) {
      for (size_t i = 0; i < rg->size(); i++) {
        if (!rg[i]->isString()) {
          throw MapParseException("Source map ranges contains non-string");
        }
        rangeSegments.push_back(rg[i]->getString());
      }
    } else if (rg->isString()) {
      rangeSegments.push_back(rg->getString());
    } else {
      throw MapParseException("Source map ranges is not an array or string");
    }

    struct OpenRange {
      DecodedRange range;
      std::optional<uint32_t> defFile;
      std::optional<uint32_t> defScope;
    };

    for (std::string_view rangeStr : rangeSegments) {
      uint32_t rangeLine = 0;
      uint32_t rangeCol = 0;
      int64_t defSourceIndex = 0;
      int64_t defScopeIndex = 0;
      std::vector<OpenRange> stack;
      size_t p = 0;
      while (p < rangeStr.size()) {
        if (rangeStr[p] == ',') {
          ++p;
          continue;
        }
        uint32_t tag = readBase64VLQUnsigned(rangeStr, p);
        if (tag == 4) { // 'E': GeneratedRangeStart
          uint32_t flags = readBase64VLQUnsigned(rangeStr, p);
          uint32_t relLine =
            (flags & 0x1) ? readBase64VLQUnsigned(rangeStr, p) : 0;
          uint32_t relCol = readBase64VLQUnsigned(rangeStr, p);
          accumulatePosition(rangeLine, rangeCol, relLine, relCol);
          OpenRange open;
          open.range.startOffset = rangeCol;
          open.range.endOffset = rangeCol;
          if (flags & 0x2) {
            int32_t srcOffset = readBase64VLQSigned(rangeStr, p);
            defSourceIndex += srcOffset;
            if (defSourceIndex < 0) {
              defSourceIndex = 0;
            }
            int64_t scpOffset = 0;
            if (srcOffset == 0) {
              scpOffset = readBase64VLQSigned(rangeStr, p);
            } else {
              defScopeIndex = 0;
              scpOffset = readBase64VLQUnsigned(rangeStr, p);
            }
            defScopeIndex += scpOffset;
            if (defScopeIndex < 0) {
              defScopeIndex = 0;
            }
            if (size_t(defSourceIndex) < parsedScopes.size() &&
                size_t(defScopeIndex) < parsedScopes[defSourceIndex].size()) {
              open.defFile = uint32_t(defSourceIndex);
              open.defScope = uint32_t(defScopeIndex);
              open.range.symbol =
                parsedScopes[defSourceIndex][defScopeIndex].symbol;
            }
          }
          while (p < rangeStr.size() && rangeStr[p] != ',') {
            readBase64VLQUnsigned(rangeStr, p);
          }
          stack.push_back(std::move(open));
        } else if (tag == 5) { // 'F': GeneratedRangeEnd
          uint32_t v1 = readBase64VLQUnsigned(rangeStr, p);
          if (p < rangeStr.size() && rangeStr[p] != ',') {
            uint32_t v2 = readBase64VLQUnsigned(rangeStr, p);
            accumulatePosition(rangeLine, rangeCol, v1, v2);
          } else {
            accumulatePosition(rangeLine, rangeCol, 0, v1);
          }
          while (p < rangeStr.size() && rangeStr[p] != ',') {
            readBase64VLQUnsigned(rangeStr, p);
          }
          if (stack.empty()) {
            throw MapParseException("Unexpected GeneratedRangeEnd in ranges");
          }
          auto finished = std::move(stack.back().range);
          stack.pop_back();
          finished.endOffset = rangeCol;
          if (stack.empty()) {
            rootRanges.push_back(std::move(finished));
          } else {
            stack.back().range.children.push_back(std::move(finished));
          }
        } else if (tag == 8) { // 'I': GeneratedRangeCallSite
          if (stack.empty()) {
            throw MapParseException(
              "Unexpected GeneratedRangeCallSite outside range");
          }
          uint32_t csSource = readBase64VLQUnsigned(rangeStr, p);
          uint32_t csLine = readBase64VLQUnsigned(rangeStr, p);
          uint32_t csCol = readBase64VLQUnsigned(rangeStr, p);
          while (p < rangeStr.size() && rangeStr[p] != ',') {
            readBase64VLQUnsigned(rangeStr, p);
          }
          stack.back().range.callSite =
            CallSitePos{csSource, csLine + 1, csCol};
        } else if (tag == 9) { // 'J': GeneratedRangeRelativeCallSite
          if (stack.empty()) {
            throw MapParseException(
              "Unexpected GeneratedRangeRelativeCallSite outside range");
          }
          SmallVector<uint32_t, 3> vals;
          while (p < rangeStr.size() && rangeStr[p] != ',') {
            vals.push_back(readBase64VLQUnsigned(rangeStr, p));
          }
          if (!vals.empty() && vals.size() <= 3) {
            uint32_t parentIdx = (vals.size() == 3) ? vals[0] : 0;
            const OpenRange* parentDefRange = nullptr;
            uint32_t seenDefs = 0;
            for (int i = int(stack.size()) - 2; i >= 0; --i) {
              if (stack[i].defFile && stack[i].defScope) {
                if (seenDefs == parentIdx) {
                  parentDefRange = &stack[i];
                  break;
                }
                ++seenDefs;
              }
            }
            if (parentDefRange) {
              const auto& parentScope = parsedScopes[*parentDefRange->defFile]
                                                    [*parentDefRange->defScope];
              uint32_t csFile = *parentDefRange->defFile;
              uint32_t csLine = parentScope.line;
              uint32_t csCol = parentScope.col;
              if (vals.size() == 3) {
                csLine += vals[1];
                csCol = vals[2];
              } else if (vals.size() == 2) {
                csLine += vals[0];
                csCol = vals[1];
              } else {
                csCol += vals[0];
              }
              stack.back().range.callSite = CallSitePos{csFile, csLine, csCol};
            }
          }
        } else {
          // VendorExtensionItem ('V' = 21) or InvalidRangeItem: ignore.
          while (p < rangeStr.size() && rangeStr[p] != ',') {
            readBase64VLQUnsigned(rangeStr, p);
          }
        }
        if (p < rangeStr.size()) {
          if (rangeStr[p] != ',') {
            throw MapParseException("Expected delimiter in ranges");
          }
          ++p;
        }
      }
      if (!stack.empty()) {
        throw MapParseException("Unclosed range in ranges");
      }
    }
  }

  mappings = m->getString();
  if (mappings.empty()) {
    // There are no mappings.
    location = 0;
    return;
  }

  numFiles = wasm.debugInfoFileNames.size();
  numSymbols = wasm.debugInfoSymbolNames.size();

  // Read the location of the first debug location.
  location = readBase64VLQ();
}

Function::DebugLocations
SourceMapReader::readDebugLocationAt(size_t currLocation) {
  while (location && location <= currLocation) {
    do {
      char next = peek();
      if (next == ',' || next == '\"') {
        // This is a 1-length entry, so the next location has no debug info.
        hasInfo = false;
        break;
      }

      hasInfo = true;
      file += readBase64VLQ();
      if (file >= numFiles) {
        throw MapParseException("Source index out of range");
      }
      line += readBase64VLQ();
      col += readBase64VLQ();

      next = peek();
      if (next == ';') {
        // Generated JS files can have multiple lines, and mappings for each
        // line are separated by ';'. Wasm files do not have lines, so there
        // should be only one generated "line".
        throw MapParseException("Unexpected mapping for 2nd generated line");
      }
      if (next == ',' || next == '\"') {
        hasSymbol = false;
        break;
      }

      hasSymbol = true;
      symbol += readBase64VLQ();
      if (symbol >= numSymbols) {
        throw MapParseException("Symbol index out of range");
      }

    } while (false);

    // Check whether there is another record to read the position for.

    if (peek() == '\"') {
      // End of records.
      location = 0;
      break;
    }
    if (get() != ',') {
      throw MapParseException("Expected delimiter");
    }

    // Set up for the next record.
    location += readBase64VLQ();
  }

  if (!hasInfo) {
    return {};
  }

  auto sym = hasSymbol ? symbol : std::optional<uint32_t>{};
  Function::DebugLocations result;

  SmallVector<const DecodedRange*, 4> activeRanges;
  const std::vector<DecodedRange>* rangeList = &rootRanges;
  while (!rangeList->empty()) {
    // Find the last range whose startOffset <= currLocation.
    auto it = std::upper_bound(rangeList->begin(),
                               rangeList->end(),
                               currLocation,
                               [](size_t offset, const DecodedRange& r) {
                                 return offset < r.startOffset;
                               });
    const DecodedRange* match = nullptr;
    while (it != rangeList->begin()) {
      --it;
      if (currLocation >= it->startOffset && currLocation < it->endOffset) {
        match = &*it;
        break;
      }
      if (it->endOffset <= currLocation) {
        break;
      }
    }
    if (!match) {
      break;
    }
    activeRanges.push_back(match);
    rangeList = &match->children;
  }

  if (activeRanges.empty()) {
    result.emplace_back(file, line, col, sym);
    return result;
  }

  std::optional<uint32_t> frameSym = activeRanges[0]->symbol;
  if (activeRanges[0]->callSite) {
    // Top-level inlined range with no enclosing parent GeneratedRange.
    const auto& cs = *activeRanges[0]->callSite;
    result.emplace_back(cs.file, cs.line, cs.col, std::nullopt);
  }

  for (size_t i = 1; i < activeRanges.size(); ++i) {
    const auto* r = activeRanges[i];
    if (r->callSite) {
      const auto& cs = *r->callSite;
      result.emplace_back(cs.file, cs.line, cs.col, frameSym);
      frameSym = r->symbol;
    }
  }

  result.emplace_back(file, line, col, sym ? sym : frameSym);
  return result;
}

uint32_t SourceMapReader::readBase64VLQUnsigned(std::string_view str,
                                                size_t& p) {
  uint64_t value = 0;
  uint32_t shift = 0;
  while (1) {
    if (p >= str.size()) {
      throw MapParseException("unexpected end of source map");
    }
    char ch = str[p++];
    if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch < 'g')) {
      // last number digit
      uint64_t digit = ch < 'a' ? ch - 'A' : ch - 'a' + 26;
      value |= digit << shift;
      if (value >= (1ULL << 32)) {
        throw MapParseException("VLQ value too large");
      }
      break;
    }
    if (!(ch >= 'g' && ch <= 'z') && !(ch >= '0' && ch <= '9') && ch != '+' &&
        ch != '/') {
      throw MapParseException("invalid VLQ digit");
    }
    uint64_t digit =
      ch > '9' ? ch - 'g' : (ch >= '0' ? ch - '0' + 20 : (ch == '+' ? 30 : 31));
    value |= digit << shift;
    shift += 5;
    if (shift >= 32) {
      throw MapParseException("VLQ value too large");
    }
  }
  return uint32_t(value);
}

int32_t SourceMapReader::readBase64VLQSigned(std::string_view str, size_t& p) {
  uint32_t value = readBase64VLQUnsigned(str, p);
  if ((value & 1) && (value >> 1) == 0) {
    return std::numeric_limits<int32_t>::min();
  }
  return (value & 1) ? -int32_t(value >> 1) : int32_t(value >> 1);
}

int32_t SourceMapReader::readBase64VLQ() {
  return readBase64VLQSigned(mappings, pos);
}

namespace {

void writeBase64VLQUnsigned(std::ostream& out, uint32_t value) {
  while (1) {
    uint32_t digit = value & 0x1F;
    value >>= 5;
    if (!value) {
      // last VLQ digit -- base64 codes 'A'..'Z', 'a'..'f'
      out << char(digit < 26 ? 'A' + digit : 'a' + digit - 26);
      break;
    }
    // more VLQ digit will follow -- add continuation bit (0x20),
    // base64 codes 'g'..'z', '0'..'9', '+', '/'
    out << char(digit < 20    ? 'g' + digit
                : digit < 30  ? '0' + digit - 20
                : digit == 30 ? '+'
                              : '/');
  }
}

void writeBase64VLQ(std::ostream& out, int32_t n) {
  uint32_t value = n >= 0 ? uint32_t(n) << 1 : (uint32_t(-n) << 1) | 1;
  writeBase64VLQUnsigned(out, value);
}

// Scopes proposal support to emit the "scopes" and "ranges" fields so consumers
// can reconstruct inlined call stacks. Binaryen's IR only stores
// per-instruction call-stack DebugLocations (no explicit lexical scope trees
// from the frontend), so we synthesize the two structures in stages. In the
// following, frameIdx refers to the index in the vector of DebugLocations of
// an instruction (i.e. frameIdx == 0 means the outermost function, which is
// the current one, and frameIdx > 0 are the inlined frames nested inside/on
// top of it).
//
//   1. Collect (`ScopeKey->ScopeBounds`): Walk locations and group all
//      authored frames into logical original function scopes, tracking each
//      scope's inclusive [minPos, maxPos] source span. Outer functions at
//      frameIdx == 0 must also receive an OriginalScope / Definition;
//      otherwise consumers like Chrome DevTools treat a stack-frame range
//      without a Definition as a hidden compiler helper and drop it (along
//      with its inlined callees) from stack traces.
//   2. Build & emit "scopes" (`ScopeTreeNode`): Turn each [minPos, maxPos]
//      into a nonempty half-open [start, end) interval (since
//      OriginalScope.[[End]] is exclusive), sort per file, merge adjacent
//      duplicates with identical (start, end, name), arrange each file's
//      scopes into a properly nested interval tree so unsigned relative VLQ
//      positions never underflow, emit "scopes" in pre-order, and record each
//      ScopeKey's pre-order scope index in scopeIndices.
//   3. Build & emit "ranges" (`OutRange`): Walk locations again to construct
//      nested GeneratedRange trees per Wasm function (closing at function
//      boundaries and bridging intra-function gaps), linking each range to
//      its OriginalScope via scopeIndices and attaching CallSites for inlined
//      frames (frameIdx > 0), then serialize to "ranges".

struct ScopePos {
  uint32_t line = 0; // 0-based
  uint32_t col = 0;  // 0-based
  bool operator==(const ScopePos& other) const = default;
  bool operator<(const ScopePos& other) const {
    return std::tie(line, col) < std::tie(other.line, other.col);
  }
  bool operator<=(const ScopePos& other) const { return !(other < *this); }
};

ScopePos toScopePos(const Function::DebugLocation& dl) {
  return {dl.lineNumber > 0 ? dl.lineNumber - 1 : 0, dl.columnNumber};
}

// Return the smallest position after p, used to turn an inclusive maxPos into
// an exclusive OriginalScope [[End]] (so the scope includes maxPos while
// minimizing overlap with other scopes on the same line). Carries into the next
// line on column overflow, and saturates at max rather than wrapping around to
// a smaller position.
ScopePos nextScopePos(ScopePos p) {
  if (p.col < std::numeric_limits<uint32_t>::max()) {
    return {p.line, p.col + 1};
  }
  if (p.line < std::numeric_limits<uint32_t>::max()) {
    return {p.line + 1, 0};
  }
  return p;
}

// Identifies which DebugLocation frames belong to the same synthesized
// OriginalScope within a source file:
//  - Named: grouped by (fileIndex, symbolNameIndex), so all locations
//    belonging to the same named function share one OriginalScope.
//  - UnnamedOuter (frameIdx == 0, no symbol name): grouped by (fileIndex, Wasm
//    funcIdx), keeping all locations of an unnamed Wasm function in one scope
//    without merging distinct unnamed functions in the same file.
//  - UnnamedInlined (frameIdx > 0, no symbol name): grouped by (fileIndex,
//    caller's file/line/col), keeping all instructions from a single inlined
//    call in one scope and one GeneratedRange while distinguishing different
//    unnamed callees (and separating an unnamed callee from an unnamed caller
//    in the same file, as we do not want them to get merged into a single
//    scope).
struct ScopeKey {
  struct Named {
    BinaryLocation symbolNameIndex = 0;
    bool operator<(const Named& other) const {
      return symbolNameIndex < other.symbolNameIndex;
    }
  };
  struct UnnamedOuter {
    size_t funcIdx = 0;
    bool operator<(const UnnamedOuter& other) const {
      return funcIdx < other.funcIdx;
    }
  };
  struct UnnamedInlined {
    BinaryLocation callerFileIndex = 0;
    BinaryLocation callerLineNumber = 1;
    BinaryLocation callerColumnNumber = 0;
    bool operator<(const UnnamedInlined& other) const {
      return std::tie(callerFileIndex, callerLineNumber, callerColumnNumber) <
             std::tie(other.callerFileIndex,
                      other.callerLineNumber,
                      other.callerColumnNumber);
    }
  };

  BinaryLocation fileIndex = 0;
  std::variant<Named, UnnamedOuter, UnnamedInlined> kind;

  bool operator<(const ScopeKey& other) const {
    return std::tie(fileIndex, kind) < std::tie(other.fileIndex, other.kind);
  }
};

ScopeKey makeScopeKey(size_t funcIdx,
                      const Function::DebugLocations& locs,
                      size_t frameIdx) {
  const auto& dl = locs[frameIdx];
  if (dl.symbolNameIndex) {
    return {dl.fileIndex, ScopeKey::Named{*dl.symbolNameIndex}};
  }
  if (frameIdx == 0) {
    return {dl.fileIndex, ScopeKey::UnnamedOuter{funcIdx}};
  }
  const auto& caller = locs[frameIdx - 1];
  return {dl.fileIndex,
          ScopeKey::UnnamedInlined{
            caller.fileIndex, caller.lineNumber, caller.columnNumber}};
}

// Tracks the inclusive [minPos, maxPos] source span (0-based) observed across
// all DebugLocations mapped to a ScopeKey, plus its optional name. Later
// converted to [minPos, nextScopePos(maxPos)) so the emitted OriginalScope has
// an exclusive [[End]] that contains every position in the scope (including
// mappings and inlined call sites).
struct ScopeBounds {
  ScopePos minPos;
  ScopePos maxPos;
  std::optional<BinaryLocation> nameIndex;
};

std::map<ScopeKey, ScopeBounds>
collectScopeBounds(const SourceMapLocations& locations,
                   const std::vector<size_t>& functionEndOffsets,
                   size_t numFiles) {
  std::map<ScopeKey, ScopeBounds> scopeBoundsMap;
  size_t funcIdx = 0;
  for (const auto& [offset, locs] : locations) {
    while (funcIdx < functionEndOffsets.size() &&
           offset >= functionEndOffsets[funcIdx]) {
      ++funcIdx;
    }
    if (!locs) {
      continue;
    }
    for (size_t frameIdx = 0; frameIdx < locs->size(); ++frameIdx) {
      const auto& dl = (*locs)[frameIdx];
      if (dl.fileIndex >= numFiles) {
        continue;
      }
      ScopeKey key = makeScopeKey(funcIdx, *locs, frameIdx);
      ScopePos pos = toScopePos(dl);
      auto [it, inserted] = scopeBoundsMap.try_emplace(
        key, ScopeBounds{pos, pos, dl.symbolNameIndex});
      if (!inserted) {
        it->second.minPos = std::min(it->second.minPos, pos);
        it->second.maxPos = std::max(it->second.maxPos, pos);
      }
    }
  }
  return scopeBoundsMap;
}

struct ScopeTreeNode {
  ScopePos start;
  ScopePos end;
  std::optional<BinaryLocation> nameIndex;
  std::vector<ScopeKey> keys;
  std::vector<size_t> children;
};

struct ScopeEmitter {
  std::ostream& out;
  const std::vector<ScopeTreeNode>& nodes;
  std::map<ScopeKey, BinaryLocation>& scopeIndices;
  ScopePos lastPos{0, 0};
  int32_t lastNameIdx = 0;
  BinaryLocation nextScopeIdx = 0;
  bool firstItem = true;

  void emitPos(ScopePos pos) {
    assert(lastPos <= pos);
    uint32_t lineDiff = pos.line - lastPos.line;
    uint32_t colDiff = (lineDiff == 0) ? (pos.col - lastPos.col) : pos.col;
    lastPos = pos;
    writeBase64VLQUnsigned(out, lineDiff);
    writeBase64VLQUnsigned(out, colDiff);
  }

  void emitNode(size_t nodeIdx) {
    const auto& node = nodes[nodeIdx];
    BinaryLocation myIdx = nextScopeIdx++;
    for (const auto& key : node.keys) {
      scopeIndices[key] = myIdx;
    }
    if (!firstItem) {
      out << ",";
    }
    firstItem = false;
    // 'B' (OriginalScopeStart) with flags = 0x4 (is stack frame) => 'E',
    // or 0x1 (has name) | 0x4 (is stack frame) => 'F'.
    out << (node.nameIndex ? "BF" : "BE");
    emitPos(node.start);
    if (node.nameIndex) {
      writeBase64VLQ(out, int32_t(*node.nameIndex) - lastNameIdx);
      lastNameIdx = int32_t(*node.nameIndex);
    }
    for (size_t childIdx : node.children) {
      emitNode(childIdx);
    }
    // 'C' (OriginalScopeEnd) at the exclusive end position.
    out << ",C";
    emitPos(node.end);
  }
};

void emitFileScopes(std::ostream& out,
                    std::vector<ScopeTreeNode>& nodes,
                    std::map<ScopeKey, BinaryLocation>& scopeIndices) {
  // Sort by start ascending, then end descending so enclosing scopes precede
  // nested scopes and unsigned relative positions never underflow.
  //
  // Note that this is not accurate in all cases: if a parent and child share
  // the same start&end, we use the nameIndex to determine their order, which
  // does not always put the parent on the outside. TODO: add more precise
  // tracking to handle this corner case.
  std::sort(nodes.begin(),
            nodes.end(),
            [](const ScopeTreeNode& a, const ScopeTreeNode& b) {
              if (a.start != b.start) {
                return a.start < b.start;
              }
              if (a.end != b.end) {
                return b.end < a.end;
              }
              return a.nameIndex < b.nameIndex;
            });

  // Deduplicate adjacent scopes in the same file that ended up with identical
  // (start, end, name) bounds. Because unnamed frames are keyed by Wasm
  // function index or call site, the same unnamed original function can produce
  // multiple ScopeKeys (e.g. inlined at N call sites, or both inlined and kept
  // out-of-line). Merging them avoids emitting redundant identical
  // OriginalScopes (which would also artificially nest inside one another in
  // the scope tree below) and lets all their GeneratedRanges share one
  // OriginalScope definition.
  size_t write = 0;
  for (size_t read = 0; read < nodes.size(); ++read) {
    if (write > 0 &&
        std::tie(nodes[read].start, nodes[read].end, nodes[read].nameIndex) ==
          std::tie(nodes[write - 1].start,
                   nodes[write - 1].end,
                   nodes[write - 1].nameIndex)) {
      // Each input node starts with a single ScopeKey from scopeBoundsMap
      // before deduplication merges duplicates into nodes[write - 1].
      assert(nodes[read].keys.size() == 1);
      nodes[write - 1].keys.push_back(nodes[read].keys[0]);
    } else {
      if (write != read) {
        nodes[write] = std::move(nodes[read]);
      }
      ++write;
    }
  }
  nodes.resize(write);

  std::vector<size_t> roots;
  std::vector<size_t> openStack;
  auto popTop = [&]() {
    size_t childIdx = openStack.back();
    openStack.pop_back();
    // Propagate a child's end to its parent on pop so every parent encloses its
    // children (handling partial overlaps) in O(N) total time.
    if (!openStack.empty() &&
        nodes[openStack.back()].end < nodes[childIdx].end) {
      nodes[openStack.back()].end = nodes[childIdx].end;
    }
  };
  for (size_t idx = 0; idx < nodes.size(); ++idx) {
    while (!openStack.empty() &&
           nodes[openStack.back()].end <= nodes[idx].start) {
      popTop();
    }
    if (openStack.empty()) {
      roots.push_back(idx);
    } else {
      nodes[openStack.back()].children.push_back(idx);
    }
    openStack.push_back(idx);
  }
  while (!openStack.empty()) {
    popTop();
  }

  out << "\"";
  ScopeEmitter emitter{out, nodes, scopeIndices};
  for (size_t rootIdx : roots) {
    emitter.emitNode(rootIdx);
  }
  out << "\"";
}

std::map<ScopeKey, BinaryLocation>
emitScopes(std::ostream& out,
           const std::map<ScopeKey, ScopeBounds>& scopeBoundsMap,
           size_t numFiles) {
  std::vector<std::vector<ScopeTreeNode>> perFileNodes(numFiles);
  for (const auto& [key, bounds] : scopeBoundsMap) {
    perFileNodes[key.fileIndex].push_back(ScopeTreeNode{
      bounds.minPos, nextScopePos(bounds.maxPos), bounds.nameIndex, {key}, {}});
  }

  std::map<ScopeKey, BinaryLocation> scopeIndices;
  out << ",\"scopes\":[";
  for (size_t i = 0; i < perFileNodes.size(); ++i) {
    if (i > 0) {
      out << ",";
    }
    if (perFileNodes[i].empty()) {
      out << "null";
      continue;
    }
    emitFileScopes(out, perFileNodes[i], scopeIndices);
  }
  out << "]";
  return scopeIndices;
}

// The caller source position for an inlined GeneratedRange.
struct CallSite {
  BinaryLocation fileIndex = 0;
  BinaryLocation lineNumber = 1;
  BinaryLocation columnNumber = 0;
  bool operator==(const CallSite& other) const = default;
};

struct ScopeDef {
  BinaryLocation fileIndex = 0;
  BinaryLocation scopeIndex = 0;
  bool operator==(const ScopeDef& other) const = default;
};

struct TargetFrame {
  std::optional<ScopeDef> def;
  bool isStackFrame = false;
  std::optional<CallSite> callSite;
  bool operator==(const TargetFrame& other) const = default;
};

// A GeneratedRange node constructed from DebugLocations to be serialized to the
// source map's "ranges" field.
struct OutRange {
  size_t startOffset = 0;
  size_t endOffset = 0;
  TargetFrame frame;
  std::vector<OutRange> children;
};

std::vector<OutRange>
buildRanges(const SourceMapLocations& locations,
            const std::vector<size_t>& functionEndOffsets,
            size_t numFiles,
            const std::map<ScopeKey, BinaryLocation>& scopeIndices) {
  std::vector<OutRange> rootRanges;
  std::vector<OutRange> openStack;
  auto closeTopRange = [&](size_t endOff) {
    auto finished = std::move(openStack.back());
    openStack.pop_back();
    finished.endOffset = endOff;
    if (finished.endOffset > finished.startOffset) {
      if (openStack.empty()) {
        rootRanges.push_back(std::move(finished));
      } else {
        openStack.back().children.push_back(std::move(finished));
      }
    }
  };

  size_t funcIdx = 0;
  std::optional<size_t> gapOffset;
  for (const auto& [offset, locs] : locations) {
    // Close all open ranges when crossing a function boundary so ranges never
    // merge or smear across distinct Wasm functions.
    while (funcIdx < functionEndOffsets.size() &&
           offset >= functionEndOffsets[funcIdx]) {
      size_t closeOff = gapOffset ? *gapOffset : functionEndOffsets[funcIdx];
      while (!openStack.empty()) {
        closeTopRange(closeOff);
      }
      gapOffset.reset();
      ++funcIdx;
    }
    if (!locs) {
      // Defer closing open ranges across intra-function gaps so ranges that
      // continue after the gap stay merged, while any range that does not
      // continue closes at gapOffset without smearing into the gap.
      if (!gapOffset && !openStack.empty()) {
        gapOffset = offset;
      }
      continue;
    }
    SmallVector<TargetFrame, 4> targetFrames;
    for (size_t frameIdx = 0; frameIdx < locs->size(); ++frameIdx) {
      const auto& dl = (*locs)[frameIdx];
      TargetFrame tf;
      if (dl.fileIndex < numFiles) {
        auto it = scopeIndices.find(makeScopeKey(funcIdx, *locs, frameIdx));
        if (it != scopeIndices.end()) {
          tf.def = ScopeDef{dl.fileIndex, it->second};
        }
      }
      tf.isStackFrame = (frameIdx == 0);
      if (frameIdx > 0 && tf.def &&
          (*locs)[frameIdx - 1].fileIndex < numFiles) {
        tf.callSite = CallSite{(*locs)[frameIdx - 1].fileIndex,
                               (*locs)[frameIdx - 1].lineNumber,
                               (*locs)[frameIdx - 1].columnNumber};
      }
      targetFrames.push_back(tf);
    }
    size_t common = 0;
    while (common < openStack.size() && common < targetFrames.size() &&
           openStack[common].frame == targetFrames[common]) {
      ++common;
    }
    size_t closeOff = gapOffset ? *gapOffset : offset;
    while (openStack.size() > common) {
      closeTopRange(closeOff);
    }
    gapOffset.reset();
    for (size_t frameIdx = common; frameIdx < targetFrames.size(); ++frameIdx) {
      OutRange r;
      r.startOffset = offset;
      r.endOffset = offset;
      r.frame = targetFrames[frameIdx];
      openStack.push_back(std::move(r));
    }
  }
  size_t finalCloseOff =
    gapOffset ? *gapOffset
              : (functionEndOffsets.empty() ? 0 : functionEndOffsets.back());
  while (!openStack.empty()) {
    closeTopRange(finalCloseOff);
  }
  return rootRanges;
}

struct RangeEmitter {
  std::ostream& out;
  size_t lastCol = 0;
  int32_t lastDefSource = 0;
  int32_t lastDefScope = 0;
  bool firstItem = true;

  void emit(const OutRange& r) {
    if (!firstItem) {
      out << ",";
    }
    firstItem = false;
    out << 'E';
    uint32_t flags = 0;
    if (r.frame.def) {
      flags |= 0x2;
    }
    if (r.frame.isStackFrame) {
      flags |= 0x4;
    }
    writeBase64VLQUnsigned(out, flags);
    writeBase64VLQUnsigned(out, uint32_t(r.startOffset - lastCol));
    lastCol = r.startOffset;
    if (r.frame.def) {
      int32_t srcDiff = int32_t(r.frame.def->fileIndex) - lastDefSource;
      lastDefSource = int32_t(r.frame.def->fileIndex);
      writeBase64VLQ(out, srcDiff);
      if (srcDiff == 0) {
        int32_t scpDiff = int32_t(r.frame.def->scopeIndex) - lastDefScope;
        writeBase64VLQ(out, scpDiff);
      } else {
        writeBase64VLQUnsigned(out, r.frame.def->scopeIndex);
      }
      lastDefScope = int32_t(r.frame.def->scopeIndex);
    }
    if (r.frame.callSite) {
      out << ",I";
      writeBase64VLQUnsigned(out, r.frame.callSite->fileIndex);
      uint32_t csLine0 =
        r.frame.callSite->lineNumber > 0 ? r.frame.callSite->lineNumber - 1 : 0;
      writeBase64VLQUnsigned(out, csLine0);
      writeBase64VLQUnsigned(out, r.frame.callSite->columnNumber);
    }
    for (const auto& child : r.children) {
      emit(child);
    }
    out << ",F";
    writeBase64VLQUnsigned(out, uint32_t(r.endOffset - lastCol));
    lastCol = r.endOffset;
  }
};

void emitRanges(std::ostream& out, const std::vector<OutRange>& rootRanges) {
  out << ",\"ranges\":[\"";
  RangeEmitter emitter{out};
  for (const auto& r : rootRanges) {
    emitter.emit(r);
  }
  out << "\"]";
}

} // anonymous namespace

void SourceMapWriter::writeMappings(std::ostream& out,
                                    const SourceMapLocations& locations) {
  size_t lastOffset = 0;
  BinaryLocation lastFileIndex = 0;
  BinaryLocation lastLineNumber = 1;
  BinaryLocation lastColumnNumber = 0;
  BinaryLocation lastSymbolNameIndex = 0;
  std::optional<Function::DebugLocation> activeMapping;
  bool firstMapping = true;
  for (const auto& [offset, locs] : locations) {
    const Function::DebugLocation* loc =
      (locs && !locs->empty()) ? &locs->back() : nullptr;
    if (loc) {
      if (activeMapping && *loc == *activeMapping) {
        continue;
      }
      if (!firstMapping) {
        out << ",";
      }
      firstMapping = false;
      writeBase64VLQ(out, int32_t(offset - lastOffset));
      lastOffset = offset;

      writeBase64VLQ(out, int32_t(loc->fileIndex - lastFileIndex));
      lastFileIndex = loc->fileIndex;

      writeBase64VLQ(out, int32_t(loc->lineNumber - lastLineNumber));
      lastLineNumber = loc->lineNumber;

      writeBase64VLQ(out, int32_t(loc->columnNumber - lastColumnNumber));
      lastColumnNumber = loc->columnNumber;

      if (loc->symbolNameIndex) {
        writeBase64VLQ(out,
                       int32_t(*loc->symbolNameIndex - lastSymbolNameIndex));
        lastSymbolNameIndex = *loc->symbolNameIndex;
      }
      activeMapping = *loc;
    } else if (activeMapping) {
      if (!firstMapping) {
        out << ",";
      }
      firstMapping = false;
      writeBase64VLQ(out, int32_t(offset - lastOffset));
      lastOffset = offset;
      activeMapping.reset();
    }
  }
}

void SourceMapWriter::writeScopesAndRanges(
  std::ostream& out,
  const SourceMapLocations& locations,
  const std::vector<size_t>& functionEndOffsets,
  size_t numFiles) {
  bool hasInlinedScopes = false;
  for (const auto& [_, locs] : locations) {
    if (locs && locs->size() > 1) {
      hasInlinedScopes = true;
      break;
    }
  }
  if (!hasInlinedScopes) {
    return;
  }

  auto scopeBoundsMap =
    collectScopeBounds(locations, functionEndOffsets, numFiles);
  auto scopeIndices = emitScopes(out, scopeBoundsMap, numFiles);
  auto rootRanges =
    buildRanges(locations, functionEndOffsets, numFiles, scopeIndices);
  emitRanges(out, rootRanges);
}

} // namespace wasm
