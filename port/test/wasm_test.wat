(module
  (import "env" "log" (func $log (param i32)))
  (import "env" "base" (global $base i32))
  (import "env" "mem2" (memory $m2 1))
  (memory (export "memory") 1 4)
  (global $counter (export "counter") (mut i32) (i32.const 7))
  (global (export "pi") f64 (f64.const 3.25))
  (table (export "tbl") 2 funcref)
  (elem (i32.const 0) $add $fib)
  (data (i32.const 16) "Hello, wasm!")

  (func $add (export "add") (param i32 i32) (result i32)
    local.get 0 local.get 1 i32.add)

  (func $fib (export "fib") (param i32) (result i32)
    local.get 0 i32.const 2 i32.lt_s
    if (result i32) local.get 0
    else
      local.get 0 i32.const 1 i32.sub call $fib
      local.get 0 i32.const 2 i32.sub call $fib
      i32.add
    end)

  (func (export "mul64") (param i64 i64) (result i64)
    local.get 0 local.get 1 i64.mul)

  (func (export "fdiv") (param f32 f32) (result f32)
    local.get 0 local.get 1 f32.div)

  (func (export "swap") (param i32 i32) (result i32 i32)
    local.get 1 local.get 0)

  ;; calls the JS import with each of 0..n-1, returns n + base
  (func (export "callLog") (param $n i32) (result i32)
    (local $i i32)
    block
      loop
        local.get $i local.get $n i32.ge_s br_if 1
        local.get $i call $log
        local.get $i i32.const 1 i32.add local.set $i
        br 0
      end
    end
    local.get $n global.get $base i32.add)

  (func (export "bump") (result i32)
    global.get $counter i32.const 1 i32.add global.set $counter
    global.get $counter)

  (func (export "grow") (param i32) (result i32)
    local.get 0 memory.grow)

  ;; sum of the first n bytes of the imported memory
  (func (export "sumMem2") (param $n i32) (result i32)
    (local $i i32) (local $s i32)
    block
      loop
        local.get $i local.get $n i32.ge_u br_if 1
        local.get $s local.get $i i32.load8_u $m2 i32.add local.set $s
        local.get $i i32.const 1 i32.add local.set $i
        br 0
      end
    end
    local.get $s)

  (func (export "trap") unreachable)

  (func (export "divz") (param i32) (result i32)
    i32.const 1 local.get 0 i32.div_s)

  (func (export "spin")
    loop br 0 end)
)
