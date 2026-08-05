/*
 * emrt.h – Minimal Emscripten runtime for the PICO-8 WebAssembly module.
 *
 * Provides the native "env" import implementations that the Emscripten-compiled
 * PICO-8 binary expects.  See reference/index.js for the JavaScript originals
 * and reference/wasm.md for the complete import list.
 */

#ifndef _EMRT_H_
#define _EMRT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <SDL3/SDL.h>
#include <wamr/wamr.h>

/*
 * Register all Emscripten runtime native functions with WAMR.
 * Must be called before wasm_runtime_load().
 */
bool emrt_register_natives(void);

/*
 * Link the WASM global imports (DYNAMICTOP_PTR, __table_base, NaN, Infinity)
 * that the PICO-8 module expects from its host environment.
 * Must be called after wasm_runtime_load() and before instantiation.
 */
bool emrt_link_globals(wasm_module_t module);

/*
 * Finish initialising the runtime after the module has been instantiated:
 *   - store the instance and the SDL3 framebuffer texture
 *   - set the active cart ROM and name
 *   - call the Emscripten startup sequence (environ constructor + _main)
 *
 * The framebuffer texture must be a 128×128 SDL_PIXELFORMAT_RGBA32
 * streaming texture.  emrt writes into it on every _SDL_UnlockSurface call.
 *
 * Returns true on success (i.e. the WASM module registered a main-loop
 * callback via _emscripten_set_main_loop).
 */
bool emrt_start(wasm_module_inst_t inst,
                const char *cart_name, const uint8_t *cart_rom,
                SDL_Texture *framebuffer);

/*
 * Update the button state for both players before each call to emrt_tick().
 * Bit layout matches pw_gamepad_buttons (left=0, right=1, up=2, down=3,
 * o=4, x=5, menu=6).
 */
void emrt_set_buttons(uint8_t player1, uint8_t player2);

/*
 * Execute one iteration of the PICO-8 main loop (the callback registered by
 * _emscripten_set_main_loop).  Returns false if the module signalled exit.
 */
bool emrt_tick(void);

/*
 * Tear down the runtime (destroy the exec env).
 * Call this before wasm_runtime_deinstantiate().
 */
void emrt_stop(void);

#endif /* _EMRT_H_ */
