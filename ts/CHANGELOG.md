# TypeScript API Changelog

## Current Trunk
- Update package scripts & dependencies

## v0.4.0 (2026-12-09T15:28Z)
- Improve deprecation warnings
- Fix `BinaryenFunction#type` type
- Fix `Module#validate` return type
- Add new overload for `ModuleFunctions#add` accepting a heap type (#9437)

## v0.3.0 (2026-11-02T02:11Z)
- Fix TypeBuilder `setArrayType` & `setSubType` signatures
- Expose heap types `exn` & `noexn`, and ref types `exnref` & `nullexnref` (#9057)
- Update `throw_ref` & `try_table` (#9057)
- Add `ThrowRef` & `TryTable` expression classes (#9057)
- Fix `ExpressionBuilder#ref.func` heap type argument
- Remove `isSigned` parameter from `wasm.{struct,array}.get()` (#9311)

## v0.2.0 (2026-09-19T00:33Z)
- Add library API for `waitqueue` instructions (#9039, #9044)
- Add library API for `publish` instructions (#9072)
- Expose WASM heap types (`binaryen.HeapType.struct`, `binaryen.HeapType.array`, `binaryen.HeapType.func`, etc.) (#8981)
- Update `ExpressionBuilder#ref.null()` to take a heap type argument
- Replace old `Feature.RelaxedAtomics` with `Feature.AcquireReleaseAtomics`,
	then add new `Feature.RelaxedAtomics` (#8982, #8983)
- Add `MemoryOrder.Relaxed` (#8984)
- Add `SideEffect.Suspends` (#9070)
- Replace `parseTextWithFeatures()` with an optional features parameter to `parseText()` (#8901)
- Replace `readBinaryWithFeatures()` with an optional features parameter to `readBinary()` (#8954)
- Add `ExpressionBuilder#string.const()` (#8951)
- Organize types, heap types, and packed types, into enums (#9098)

## v0.1.0 (2026-07-08T00:43Z)
- Init
