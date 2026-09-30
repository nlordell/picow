(module
  (import "env" "memory" (memory 2))
  (import "env" "_emscripten_set_main_loop"
    (func $emscripten_set_main_loop (param i32 i32 i32)))

  (func (export "___emscripten_environ_constructor"))

  (global $ptr (mut i32) (i32.const 65536))
  (func (export "stackAlloc") (param $size i32) (result i32)
    (local $ret i32)
    (local.set $ret (global.get $ptr))
    (global.set $ptr
      (i32.and
        (i32.add
          (i32.add
            (global.get $ptr)
            (local.get $size))
          (i32.const 15))
        (i32.const -16)))
    (local.get $ret))

  (func (export "_main") (param i32 i32) (result i32)
    (call $emscripten_set_main_loop
      (i32.const 1)
      (i32.const 0)
      (i32.const 0))
    (i32.const 0))

  (func (export "dynCall_v") (param i32))

  (func (export "_mix_0") (param $a i32) (param $b i32) (result i32)
    (i32.mul
      (local.get $a)
      (local.get $b)))
)
