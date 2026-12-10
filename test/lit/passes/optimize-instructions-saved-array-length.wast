;; RUN: wasm-opt %s -all -O3 -S -o - | filecheck %s --check-prefix=DEFAULT
;; RUN: wasm-opt %s -all -O3 --pass-arg=optimize-instructions-assume-small-arrays -S -o - | filecheck %s --check-prefix=SMALL
;; RUN: wasm-opt %s -all --optimize-instructions --pass-arg=optimize-instructions-assume-small-arrays -S -o - | filecheck %s --check-prefix=SMALL

(module
  (type $array (array i32))
  (import "env" "use_len" (func $use_len (param i32)))

  ;; Keeping the length live across the call prevents inlining it into the
  ;; comparison. The saved value should still qualify in small-array mode.
  ;; DEFAULT-LABEL: (func $saved (type
  ;; DEFAULT:       (call $use_len
  ;; DEFAULT:       (i32.lt_s
  ;; DEFAULT:       (i32.ge_s
  ;; SMALL-LABEL:   (func $saved (type
  ;; SMALL:         (call $use_len
  ;; SMALL:         (i32.ge_u
  (func $saved (export "saved") (param $x i32) (param $array (ref $array))
    (result i32)
    (local $len i32)
    (local.set $len (array.len (local.get $array)))
    (call $use_len (local.get $len))
    (i32.or
      (i32.lt_s (local.get $x) (i32.const 0))
      (i32.ge_s (local.get $x) (local.get $len))
    )
  )

  ;; A different assignment can make the same local negative.
  ;; SMALL-LABEL: (func $possibly-negative (type
  ;; SMALL:       (call $use_len
  ;; SMALL:       (i32.lt_s
  ;; SMALL:       (i32.ge_s
  (func $possibly-negative (export "possibly-negative") (param $x i32)
    (param $array (ref $array)) (param $override i32) (result i32)
    (local $len i32)
    (local.set $len (array.len (local.get $array)))
    (if (local.get $override)
      (then (local.set $len (i32.const -1)))
    )
    (call $use_len (local.get $len))
    (i32.or
      (i32.lt_s (local.get $x) (i32.const 0))
      (i32.ge_s (local.get $x) (local.get $len))
    )
  )
)
