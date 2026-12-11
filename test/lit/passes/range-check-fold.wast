;; RUN: wasm-opt %s -O3 -S -o - | filecheck %s
;; RUN: wasm-opt %s -O3 --converge -S -o - | filecheck %s

(module
  (import "env" "fail" (func $fail))

  ;; The folded check still proves x is nonnegative in the success arm.
  ;; CHECK-LABEL: (func $masked-bound (param
  ;; CHECK:        (i32.{{gt_u|le_u}}
  ;; CHECK-NOT:    (call $fail)
  (func $masked-bound (export "masked-bound") (param $x i32) (param $n i32)
    (result i32)
    (if (result i32)
      (i32.and
        (i32.ge_s (local.get $x) (i32.const 0))
        (i32.lt_s (local.get $x) (i32.and (local.get $n) (i32.const 255)))
      )
      (then
        (if (i32.lt_s (local.get $x) (i32.const 0)) (then (call $fail)))
        (local.get $x)
      )
      (else (i32.const -1))
    )
  )
)
