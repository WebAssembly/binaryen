;; End-to-end test verifying that Chrome DevTools actually consumes Binaryen's
;; emitted ECMA-426 source map "scopes" and "ranges" fields to reconstruct
;; inlined WebAssembly call stacks in the DevTools Console.

;; REQUIRES: puppeteer

;; RUN: wasm-opt %s --inlining -o %t.wasm -osm %t.wasm.map -osu test.wasm.map -q
;; RUN: node %S/devtools_stack_runner.mjs %t.wasm %t.wasm.map outer outer_unnamed outer_import | filecheck %s

;; Note: Chrome DevTools displays 1-based column numbers (source map columns are
;; 0-based).

;; CHECK:      === EXPORT outer ===
;; CHECK-NEXT: test.html:{{[0-9]+}} RuntimeError: unreachable
;; CHECK-NEXT:     at InnerFunc (inner.cpp:30:2)
;; CHECK-NEXT:     at MidFunc (mid.cpp:20:4)
;; CHECK-NEXT:     at OuterFunc (caller.cpp:10:6)
;; CHECK-NEXT:     at window.runExports (test.html:{{.*}})

;; CHECK:      === EXPORT outer_unnamed ===
;; CHECK-NEXT: test.html:{{[0-9]+}} RuntimeError: unreachable
;; CHECK-NEXT:     at a.cpp:4:3
;; CHECK-NEXT:     at a.cpp:8:3
;; CHECK-NEXT:     at window.runExports (test.html:{{.*}})

;; CHECK:      === EXPORT outer_import ===
;; CHECK-NEXT: test.html:{{[0-9]+}} Error: from-import
;; CHECK-NEXT:     at logError (test.html:{{.*}})
;; CHECK-NEXT:     at InnerImportFunc (inner.cpp:50:4)
;; CHECK-NEXT:     at OuterImportFunc (caller.cpp:40:6)
;; CHECK-NEXT:     at window.runExports (test.html:{{.*}})

;; CHECK:      === DONE ===

(module
  (import "env" "logError" (func $logError))
  (export "outer" (func $outer))
  (export "outer_unnamed" (func $outer_unnamed))
  (export "outer_import" (func $outer_import))

  ;; 3-level named inlining trapping with unreachable.
  (func $outer
    ;;@ caller.cpp:10:5:OuterFunc
    (call $mid)
  )
  (func $mid
    ;;@ mid.cpp:20:3:MidFunc
    (call $inner)
  )
  (func $inner
    ;;@ inner.cpp:30:1:InnerFunc
    (unreachable)
  )

  ;; Unnamed outer and inlined callee in the same source file.
  (func $outer_unnamed
    ;;@ a.cpp:8:2
    (call $inner_unnamed)
  )
  (func $inner_unnamed
    ;;@ a.cpp:4:2
    (unreachable)
  )

  ;; Inlined function calling an imported JS function that logs `new Error()`.
  (func $outer_import
    ;;@ caller.cpp:40:5:OuterImportFunc
    (call $inner_import)
  )
  (func $inner_import
    ;;@ inner.cpp:50:3:InnerImportFunc
    (call $logError)
  )
)
