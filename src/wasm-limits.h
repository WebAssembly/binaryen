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

#ifndef wasm_wasm_limits_h
#define wasm_wasm_limits_h

#include <stdint.h>

namespace wasm {

// wasm VMs on the web have decided to impose some limits on what they
// accept (see e.g. https://github.com/v8/v8/blob/main/src/wasm/wasm-limits.h).
enum WebLimitations : uint32_t {
  MaxDataSegments = 100 * 1000,
  MaxTableSize = 10 * 1000 * 1000,
  MaxFunctionBodySize = 128 * 1024,
  MaxFunctionLocals = 50 * 1000,
  MaxFunctionParams = 1000,
  // We assume that no array has 2^31 or more elements, so that array.len is
  // never negative as a signed i32. The spec allows longer arrays, but VMs on
  // the web do not create them: V8 and JavaScriptCore limit an array to about
  // 1 GiB, and SpiderMonkey to 1987654321 bytes. This bound is looser than
  // any of those; all we need is a clear sign bit. For V8 and SpiderMonkey see
  // https://github.com/v8/v8/blob/250ff120e39a55b2a8db33489994a874cdc3d776/src/wasm/wasm-objects.h#L2028-L2038
  // https://github.com/mozilla-firefox/firefox/blob/6db35b8f6d30d573a2814f1e9bf91e6464e519f2/js/src/wasm/WasmConstants.h#L1239-L1246
  MaxArrayLength = (1u << 31) - 1
};

// Web limits allow up to 1000 function parameters, but other implementations,
// such as those on the JVM, only allow up to 255. Do not allow optimizations to
// introduce functions with more than this many parameters.
static constexpr int MaxSyntheticFunctionParams = 255;

} // namespace wasm

#endif // wasm_wasm_limits_h
