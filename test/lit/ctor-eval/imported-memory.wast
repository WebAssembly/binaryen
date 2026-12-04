;; RUN: wasm-ctor-eval %s --ctors=init,read --quiet -S -o - | filecheck %s

(module
 (import "host" "memory" (memory 1))
 (data (i32.const 8) "abc")

 ;; The host can populate the bytes before the data segment.
 ;; CHECK: (data $0 (i32.const 8) "abc")
 ;; CHECK-NOT: (export "init"
 ;; CHECK: (export "read"
 (func (export "init"))
 (func (export "read") (result i32)
  ;; CHECK: (i32.load8_u
  (i32.load8_u (i32.const 0))
 )
)
