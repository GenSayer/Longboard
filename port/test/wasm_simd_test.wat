;; SIMD smoke test for the browser (the wasm3 spec suite covers the semantics:
;; RUN_SIMD=only run-spec-test.py).  Scalar results only, as JS cannot pass a
;; v128.  Assemble with wat2wasm --enable-relaxed-simd.
(module
  (memory (export "mem") 1)
  (global $g (mut v128) (v128.const i32x4 1 2 3 4))

  ;; sum of n i32s at p, four at a time
  (func (export "sum_i32") (param $p i32) (param $n i32) (result i32)
    (local $acc v128) (local $i i32)
    (block $done
      (loop $l
        (br_if $done (i32.ge_u (local.get $i) (local.get $n)))
        (local.set $acc (i32x4.add (local.get $acc)
          (v128.load (i32.add (local.get $p) (i32.shl (local.get $i) (i32.const 2))))))
        (local.set $i (i32.add (local.get $i) (i32.const 4)))
        (br $l)))
    (i32.add
      (i32.add (i32x4.extract_lane 0 (local.get $acc)) (i32x4.extract_lane 1 (local.get $acc)))
      (i32.add (i32x4.extract_lane 2 (local.get $acc)) (i32x4.extract_lane 3 (local.get $acc)))))

  ;; dot product of n f32s at a and b
  (func (export "dot_f32") (param $a i32) (param $b i32) (param $n i32) (result f32)
    (local $acc v128) (local $i i32) (local $o i32)
    (block $done
      (loop $l
        (br_if $done (i32.ge_u (local.get $i) (local.get $n)))
        (local.set $o (i32.shl (local.get $i) (i32.const 2)))
        (local.set $acc (f32x4.add (local.get $acc)
          (f32x4.mul (v128.load (i32.add (local.get $a) (local.get $o)))
                     (v128.load (i32.add (local.get $b) (local.get $o))))))
        (local.set $i (i32.add (local.get $i) (i32.const 4)))
        (br $l)))
    (f32.add
      (f32.add (f32x4.extract_lane 0 (local.get $acc)) (f32x4.extract_lane 1 (local.get $acc)))
      (f32.add (f32x4.extract_lane 2 (local.get $acc)) (f32x4.extract_lane 3 (local.get $acc)))))

  ;; a v128 through a call, a block result and select
  (func $twice (param v128) (result v128)
    (i32x4.add (local.get 0) (local.get 0)))
  (func (export "call_v128") (param $c i32) (result i32)
    (local $v v128)
    (local.set $v
      (select
        (block (result v128) (call $twice (global.get $g)))
        (v128.const i32x4 9 9 9 9)
        (local.get $c)))
    (i32x4.extract_lane 3 (local.get $v)))

  ;; byte shuffle and saturating add, read back as an i64
  (func (export "shuffle") (result i64)
    (i64x2.extract_lane 0
      (i8x16.add_sat_u
        (i8x16.shuffle 15 14 13 12 11 10 9 8 7 6 5 4 3 2 1 0
          (v128.const i8x16 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15)
          (v128.const i8x16 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0))
        (v128.const i8x16 250 250 250 250 250 250 250 250 0 0 0 0 0 0 0 0))))

  ;; bitmask of a compare
  (func (export "bitmask") (param $x i32) (result i32)
    (i8x16.bitmask (i8x16.gt_s (i8x16.splat (local.get $x))
      (v128.const i8x16 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15))))

  ;; relaxed: madd and laneselect
  (func (export "relaxed") (result f32)
    (f32x4.extract_lane 2
      (f32x4.relaxed_madd (v128.const f32x4 1 2 3 4) (v128.const f32x4 2 2 2 2)
        (i32x4.relaxed_laneselect (v128.const f32x4 10 10 10 10) (v128.const f32x4 20 20 20 20)
          (v128.const i32x4 -1 0 -1 0)))))

  ;; out-of-bounds load traps
  (func (export "oob") (result i32)
    (i32x4.extract_lane 0 (v128.load (i32.const 65530))))
)
