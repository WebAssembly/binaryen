;; RUN: wasm-opt %s --constraint-analysis -S -o - | filecheck %s

(module
  (import "env" "fail" (func $fail))

  ;; The false arm of x >u bound also proves x is nonnegative.
  ;; CHECK-LABEL: (func $masked-bound-else (param
  ;; CHECK:        (i64.gt_u
  ;; CHECK-NOT:    (i64.lt_s
  ;; CHECK:        (i32.const 0)
  ;; CHECK-LABEL: (func $overwritten-local (param
  (func $masked-bound-else (export "masked-bound-else") (param $x i64) (param $n i64)
    (if
      (i64.gt_u (local.get $x) (i64.and (local.get $n) (i64.const 255)))
      (then (call $fail))
      (else
        (if (i64.lt_s (local.get $x) (i64.const 0)) (then (call $fail)))
      )
    )
  )

  ;; If the bound overwrites x after the comparison reads it, the inner test
  ;; applies to a different value and must remain.
  ;; CHECK: (i32.lt_s
  ;; CHECK: (call $fail)
  (func $overwritten-local (export "overwritten-local") (param $x i32) (param $n i32)
    (if
      (i32.lt_u
        (local.get $x)
        (i32.and (local.tee $x (local.get $n)) (i32.const 255))
      )
      (then
        (if (i32.lt_s (local.get $x) (i32.const 0)) (then (call $fail)))
      )
    )
  )
)
