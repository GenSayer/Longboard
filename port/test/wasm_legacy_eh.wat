;; Legacy exception handling (try / catch / catch_all / rethrow / delegate),
;; the pre-standard form Emscripten emits by default.  Assemble with
;; wat2wasm --enable-exceptions (see port/test/wasm_legacy_eh.html).
(module
  (import "env" "jsthrow" (func $jsthrow (param i32)))
  (import "env" "log" (func $log (param i32)))
  (tag $e0 (param i32))
  (tag $e1 (param i32 i64))
  (tag $e2)
  (export "e0" (tag $e0))

  ;; caught by its own tag: the payload comes out
  (func (export "catch_payload") (result i32)
    (try (result i32)
      (do (throw $e0 (i32.const 42)))
      (catch $e0)))

  ;; two values, the second clause matches
  (func (export "catch_second") (result i64)
    (local $b i64)
    (try (result i64)
      (do (throw $e1 (i32.const 1) (i64.const 7)))
      (catch $e0 (drop) (i64.const -1))
      (catch $e1 (local.set $b) (i64.extend_i32_s) (local.get $b) (i64.add))))

  ;; catch_all takes what no catch names
  (func (export "catch_all") (result i32)
    (try (result i32)
      (do (throw $e2))
      (catch $e0)
      (catch_all (i32.const 99))))

  ;; no throw: the body's value
  (func (export "no_throw") (result i32)
    (try (result i32)
      (do (i32.const 5))
      (catch_all (i32.const 6))))

  ;; try with a parameter; the handler doesn't see it
  (func (export "try_param") (param i32) (result i32)
    (local.get 0)
    (try (param i32) (result i32)
      (do (i32.const 1) (i32.add) (throw $e0))
      (catch $e0 (i32.const 100) (i32.add))))

  ;; rethrow to an outer handler
  (func (export "rethrow") (result i32)
    (try (result i32)
      (do
        (try (result i32)
          (do (throw $e0 (i32.const 3)))
          (catch $e0 (drop) (rethrow 0))))
      (catch $e0 (i32.const 10) (i32.mul))))

  ;; rethrow from a nested block inside the catch
  (func (export "rethrow_nested") (result i32)
    (try (result i32)
      (do
        (try (result i32)
          (do (throw $e0 (i32.const 4)))
          (catch_all
            (block (rethrow 1))
            (i32.const 0))))
      (catch $e0)))

  ;; delegate skips the middle try's handler
  (func (export "delegate") (result i32)
    (try (result i32)
      (do
        (try (result i32)
          (do
            (try (result i32)
              (do (throw $e0 (i32.const 8)))
              (delegate 1)))
          (catch $e0 (drop) (i32.const -1))))
      (catch $e0 (i32.const 1) (i32.add))))

  ;; delegate 0 lands in the enclosing try
  (func (export "delegate0") (result i32)
    (try (result i32)
      (do
        (try (result i32)
          (do (throw $e0 (i32.const 20)))
          (delegate 0)))
      (catch $e0 (i32.const 2) (i32.add))))

  ;; delegate to the caller
  (func $deleg_out (result i32)
    (try (result i32)
      (do
        (try (result i32)
          (do (throw $e0 (i32.const 30)))
          (delegate 1)))
      (catch_all (i32.const -1))))
  (func (export "delegate_caller") (result i32)
    (try (result i32)
      (do (call $deleg_out))
      (catch $e0 (i32.const 3) (i32.add))))

  ;; branch out of a try body, then a throw outside must not be caught by it
  (func (export "branch_out") (result i32)
    (block $out
      (try
        (do (br $out))
        (catch_all (unreachable))))
    (try (result i32)
      (do (throw $e0 (i32.const 11)))
      (catch $e0)))

  ;; a JS exception through an import: catch_all sees it
  (func (export "catch_js") (result i32)
    (try (result i32)
      (do (call $jsthrow (i32.const 0)) (i32.const 0))
      (catch_all (i32.const 77))))

  ;; a JS exception rethrown back out to JS keeps its identity
  (func (export "rethrow_js")
    (try
      (do (call $jsthrow (i32.const 1)))
      (catch_all (rethrow 0))))

  ;; uncaught: leaves as a WebAssembly.Exception
  (func (export "uncaught")
    (throw $e0 (i32.const 123)))

  ;; a loop that throws and catches many times
  (func (export "loop") (param i32) (result i32)
    (local i32)
    (block $done
      (loop $l
        (br_if $done (i32.eqz (local.get 0)))
        (try
          (do (throw $e0 (local.get 0)))
          (catch $e0 (local.get 1) (i32.add) (local.set 1)))
        (local.set 0 (i32.sub (local.get 0) (i32.const 1)))
        (br $l)))
    (local.get 1))
)
