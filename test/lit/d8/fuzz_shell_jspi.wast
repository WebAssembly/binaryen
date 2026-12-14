;; This fails on windows-ARM on CI for unclear reasons. v8 is somehow not
;; properly installed.
;; REQUIRES: linux, v8

(module
  (import "fuzzing-support" "log-i32" (func $log (param i32)))

  (func $a (export "a") (result i32)
    (i32.const 10)
  )

  (func $b (export "b") (result i32)
    (i32.const 20)
  )

  (func $c (export "c") (result i32)
    (i32.const 30)
  )

  (func $d (export "d") (result i32)
    (i32.const 40)
  )

  (func $e (export "e") (result i32)
    (i32.const 50)
  )
)

;; Apply JSPI: first, prepend JSPI = 1.

;; RUN: echo "JSPI = 1;" > %t.js

;; Second, remove comments around async and await: feed fuzz_shell.js into node
;; as stdin, so all node needs to do is read stdin, do the replacements, and
;; write to stdout.

;; RUN: cat %S/../../../scripts/fuzz_shell.js | node -e "process.stdout.write(require('fs').readFileSync(0, 'utf-8').replace(/[/][*] async [*][/]/g, 'async').replace(/[/][*] await [*][/]/g, 'await'))" >> %t.js

;; Append another run with a random seed, so we reorder and delay execution.
;; RUN: echo "callExports(42);" >> %t.js

;; Run that JS shell with our wasm.
;; RUN: wasm-opt %s -o %t.wasm -q
;; RUN: v8 --wasm-staging %t.js -- %t.wasm | filecheck %s
;;
;; The output here looks a little out of order, in particular because we do not
;; |await| the toplevel callExports() calls. That |await| is only valid if we
;; pass --module, which we do not fuzz with. As a result, the first await
;; operation in the first callExports() leaves that function and continues to
;; the next, but we do get around to executing all the things we need. In
;; particular, the output here should contain two "node result" lines for each
;; of the 5 functions (one from each callExports()). The important thing is that
;; we get a random-like ordering, which includes some defers (each of which has
;; a later finish), showing that we interleave stacks.
;;
;; CHECK: [fuzz-exec] export a
;; CHECK: [fuzz-exec] export b
;; CHECK: [fuzz-exec] note result: a => 10
;; CHECK: [fuzz-exec] export b
;; CHECK: [fuzz-exec] note result: b => 20
;; CHECK: [fuzz-exec] export a
;; CHECK: (jspi: defer a)
;; CHECK: [fuzz-exec] export d
;; CHECK: (jspi: defer d)
;; CHECK: [fuzz-exec] export e
;; CHECK: [fuzz-exec] note result: b => 20
;; CHECK: [fuzz-exec] export c
;; CHECK: [fuzz-exec] note result: e => 50
;; CHECK: [fuzz-exec] export c
;; CHECK: (jspi: defer c)
;; CHECK: [fuzz-exec] export c
;; CHECK: (jspi: finish c)
;; CHECK: [fuzz-exec] note result: c => 30
;; CHECK: [fuzz-exec] export d
;; CHECK: [fuzz-exec] note result: c => 30
;; CHECK: [fuzz-exec] export d
;; CHECK: (jspi: finish d)
;; CHECK: [fuzz-exec] note result: d => 40
;; CHECK: [fuzz-exec] export e
;; CHECK: [fuzz-exec] note result: d => 40
;; CHECK: [fuzz-exec] export a
;; CHECK: (jspi: finish a)
;; CHECK: [fuzz-exec] note result: a => 10
;; CHECK: [fuzz-exec] note result: e => 50

