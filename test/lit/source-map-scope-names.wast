;; RUN: wasm-opt %s --inlining -o %t.wasm -osm %t.map -g -q
;; RUN: filecheck %s < %t.map

;; Each function starts a new scope even if another function has the same
;; display name. In particular, the scope for f at line 2 must end before
;; g's call site at line 3.
;; CHECK: "names":["g","f","h"]
;; CHECK-SAME: "scopes":["BFAAA,CAB,BFBAC,CAB,BFBAD,CAB,BFBAE,CAB,BFBAD,CAB"]
;; CHECK-SAME: "ranges":["EGxBAA,FB,EGDAC,FB,EGDAC,ECAAC,IACA,FB,FA,EGDAC,FB"]

(module
  (func (export "g1")
    ;;@ a.cpp:1:0:g
    (nop)
  )
  (func (export "f1")
    ;;@ a.cpp:2:0:f
    (nop)
  )
  (func (export "g2")
    ;;@ a.cpp:3:0:g
    (call $h)
  )
  (func $h
    ;;@ a.cpp:4:0:h
    (unreachable)
  )
  (func (export "f2")
    ;;@ a.cpp:5:0:f
    (nop)
  )
)
