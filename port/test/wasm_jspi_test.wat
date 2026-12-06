;; JS Promise Integration test module (WebAssembly.Suspending / promising).
;; Assemble with wat2wasm --enable-exceptions.
(module
  (import "js" "get" (func $get (param i32) (result i32)))
  (import "js" "sync" (func $sync (result i32)))
  (import "js" "tag" (tag $jstag (param externref)))
  (global $total (export "total") (mut i32) (i32.const 0))

  ;; adds up get(1) .. get(n): each call suspends until its promise settles
  (func (export "sum") (param $n i32) (result i32)
    (local $i i32) (local $acc i32)
    (block $done
      (loop $l
        (br_if $done (i32.ge_u (local.get $i) (local.get $n)))
        (local.set $i (i32.add (local.get $i) (i32.const 1)))
        (local.set $acc (i32.add (local.get $acc) (call $get (local.get $i))))
        (global.set $total (local.get $acc))
        (br $l)))
    (local.get $acc))

  ;; a suspension deep in the call stack
  (func $deep (param $d i32) (result i32)
    (if (result i32) (i32.eqz (local.get $d))
      (then (call $get (i32.const 100)))
      (else (i32.add (i32.const 1) (call $deep (i32.sub (local.get $d) (i32.const 1)))))))
  (func (export "deep") (param i32) (result i32)
    (call $deep (local.get 0)))

  ;; a rejected promise is thrown in at the call, and caught here
  (func (export "catch_reject") (result i32)
    (block $h (result externref)
      (try_table (catch $jstag $h)
        (drop (call $get (i32.const -1))))
      (return (i32.const 0)))
    (drop)
    (i32.const 7))

  ;; a suspending import without promising: SuspendError, caught as a JS exception
  (func (export "no_promising") (result i32)
    (block $h (result externref)
      (try_table (catch $jstag $h)
        (drop (call $sync)))
      (return (i32.const 0)))
    (drop)
    (i32.const 9))
)
