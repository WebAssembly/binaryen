;; Test memory hashing. We should emit a memory and some calls to hash it.

;; RUN: wasm-opt %s.dat -all -ttf -S -o - | filecheck %s
;; CHECK: call $hashMemory
;; CHECK: call $hashMemory

