;; RUN: wasm-ctor-eval %s --ctors=init,read --quiet -S -o - | filecheck %s
;; RUN: wasm-ctor-eval %s --ctors=init,wasi --ignore-external-input -S -o - | filecheck %s --check-prefix=WASI

(module
 (import "host" "memory" (memory 1))
 (import "wasi_snapshot_preview1" "args_sizes_get"
  (func $args_sizes_get (param i32 i32) (result i32))
 )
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

 ;; The WASI stub writes to memory directly through the external interface.
 ;; WASI: trying to eval wasi
 ;; WASI-NEXT: ...stopping (in block) since could not eval: access to imported memory
 ;; WASI: (export "wasi"
 (func (export "wasi") (result i32)
  ;; WASI: (call $args_sizes_get
  (call $args_sizes_get (i32.const 0) (i32.const 4))
 )
)
