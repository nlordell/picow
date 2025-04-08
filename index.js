async function main() {
  console.log("LOADING...");

  const response = await fetch("export/pico8.wasm");
  const instance = await WebAssembly.instantiateStreaming(response, imports());
  console.log(instance);
}

function imports() {
  const notImplemented = () => {
    throw new Error("not implemented");
  };
  return {
    env: {
      abort: notImplemented,
      setTempRet0: notImplemented,
      getTempRet0: notImplemented,
      invoke_vii: notImplemented,
      _SDL_ClearError: notImplemented,
      _SDL_GetError: notImplemented,
      _SDL_GetModState: notImplemented,
      _SDL_GetMouseState: notImplemented,
      _SDL_GetTicks: notImplemented,
      _SDL_GetWindowSize: notImplemented,
      _SDL_Init: notImplemented,
      _SDL_LockAudio: notImplemented,
      _SDL_LockSurface: notImplemented,
      _SDL_PollEvent: notImplemented,
      _SDL_SetVideoMode: notImplemented,
      _SDL_UnlockAudio: notImplemented,
      _SDL_UnlockSurface: notImplemented,
      ___buildEnvironment: notImplemented,
      ___lock: notImplemented,
      ___setErrNo: notImplemented,
      ___syscall140: notImplemented,
      ___syscall145: notImplemented,
      ___syscall146: notImplemented,
      ___syscall195: notImplemented,
      ___syscall220: notImplemented,
      ___syscall221: notImplemented,
      ___syscall5: notImplemented,
      ___syscall54: notImplemented,
      ___syscall6: notImplemented,
      ___unlock: notImplemented,
      _abort: notImplemented,
      _emscripten_asm_const_i: notImplemented,
      _emscripten_asm_const_ii: notImplemented,
      _emscripten_asm_const_iii: notImplemented,
      _emscripten_asm_const_iiiii: notImplemented,
      _emscripten_asm_const_iiiiiii: notImplemented,
      _emscripten_asm_const_iiiiiiiii: notImplemented,
      _emscripten_async_wget_data: notImplemented,
      _emscripten_get_heap_size: notImplemented,
      _emscripten_memcpy_big: notImplemented,
      _emscripten_resize_heap: notImplemented,
      _emscripten_run_script: notImplemented,
      _emscripten_set_main_loop: notImplemented,
      _exit: notImplemented,
      _gmtime: notImplemented,
      _localtime: notImplemented,
      _longjmp: notImplemented,
      _strftime: notImplemented,
      _time: notImplemented,
      abortOnCannotGrowMemory: notImplemented,
      __table_base: 0,
      DYNAMICTOP_PTR: 0,
      memory: new WebAssembly.Memory({
        initial: 2048,
        maximum: 2048,
      }),
      table: new WebAssembly.Table({
        initial: 309,
        maximum: 309,
        element: "anyfunc",
      }),
    },
    global: {
      "NaN": NaN,
      "Infinity": Infinity,
    },
  };
}

window.addEventListener("load", () =>
  main().catch((err) => {
    document.querySelector("#console").textContent = err.toString();
  }));
