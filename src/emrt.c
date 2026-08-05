/*
 * emrt.c – Minimal Emscripten runtime for the PICO-8 WebAssembly module.
 *
 * Every function here corresponds to an import in the "env" module as listed
 * in reference/wasm.md.  The JavaScript originals live in reference/index.js;
 * the call trace used to identify which constants matter is reference/log.txt.
 *
 * Memory model
 * ─────────────
 * PICO-8 was compiled by Emscripten with a 128 MB linear-memory layout.
 * The first ~3 MB contains static data (strings, globals …) and a small
 * emulated C stack.  The dynamic heap grows upward from there.
 *
 * SDL surface layout (Emscripten asm.js SDL 1.2 compatibility shim)
 * ───────────────────────────────────────────────────────────────────
 *   +0   flags    i32
 *   +4   format   i32  (pointer to pixel-format struct)
 *   +8   w        i32
 *   +12  h        i32
 *   +16  pitch    i32  (bytes per row = w × 4)
 *   +20  pixels   i32  (WASM pointer to pixel data; filled in LockSurface)
 *   +28  clip.x   i32
 *   +32  clip.y   i32
 *   +36  clip.w   i32
 *   +40  clip.h   i32
 *   Total: 60 bytes
 *
 * ASM_CONSTS indices
 * ───────────────────
 * The _emscripten_asm_const_* functions index into an array of JS closures
 * that form the main PICO-8 ↔ host interface.  Index assignments are taken
 * from the ASM_CONSTS array starting at line 906 of reference/index.js and
 * confirmed against reference/log.txt.
 */

#include "emrt.h"
#include "sysroot.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <SDL3/SDL.h>
#include <wamr/wamr.h>
#include <wamr/core/iwasm/include/wasm_export.h>

/* ═══════════════════════════════════════════════════════════════════════════
 * Runtime state
 * ═══════════════════════════════════════════════════════════════════════════ */

static struct {
    wasm_module_inst_t inst;
    wasm_exec_env_t    exec_env;
    SDL_Texture       *fb_texture; /* 128×128 SDL_PIXELFORMAT_RGBA32 texture  */

    /* Cart data ─ set by emrt_start() */
    const char    *cart_name;
    const uint8_t *cart_rom;
    size_t         cart_rom_pos;  /* sequential read cursor                   */
    size_t         cart_name_pos; /* sequential name-char cursor (ASM_CONST 4)*/

    /* Input ─ updated each frame by emrt_set_buttons() */
    uint8_t buttons[2]; /* player 1 and player 2 button bitmasks             */
    int     button_i;   /* iterator index for ASM_CONST 14                   */

    /* SDL emulation */
    uint64_t sdl_start_ms;
    uint32_t screen_surf;   /* WASM address of the SDL surface struct        */
    uint32_t screen_pixels; /* WASM address of the pixel buffer              */
    bool     has_surface;

    /* Main-loop callback registered by _emscripten_set_main_loop */
    uint32_t loop_func;
    bool     has_loop;

    /* Emscripten TempRet0 register (high word of emulated i64 returns) */
    int32_t temp_ret0;

    /* Virtual file-descriptor 3 → pico8.data.pod */
    bool   fd3_open;
    size_t fd3_pos;

    /* Persistent WASM allocation for struct tm written by _gmtime/_localtime */
    uint32_t tm_wasm;   /* 11 × i32 = 44 bytes                               */
} em;

/* ═══════════════════════════════════════════════════════════════════════════
 * Memory helpers
 * ═══════════════════════════════════════════════════════════════════════════ */

/* Convert a 32-bit WASM linear-memory offset to a native pointer. */
static inline void *wptr(uint32_t off) {
    return wasm_runtime_addr_app_to_native(em.inst, off);
}

static inline int32_t rdi32(uint32_t off) {
    int32_t v; memcpy(&v, wptr(off), 4); return v;
}

static inline void wri32(uint32_t off, int32_t v) {
    memcpy(wptr(off), &v, 4);
}

static inline const char *wstr(uint32_t off) {
    return (const char *)wptr(off);
}

/* Read one i32 from a varargs block and advance the cursor by 4. */
static inline int32_t varead(uint32_t *va) {
    int32_t v = rdi32(*va); *va += 4; return v;
}

/* ═══════════════════════════════════════════════════════════════════════════
 * ASM_CONSTS dispatch
 *
 * Each constant maps to an inline JS closure in reference/index.js.  We
 * implement the ones that affect observable behaviour and stub the rest.
 * ═══════════════════════════════════════════════════════════════════════════ */

static int32_t asm_const(int32_t code,
                          int32_t a0, int32_t a1, int32_t a2, int32_t a3,
                          int32_t a4, int32_t a5, int32_t a6, int32_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    switch (code) {
    /*  0 – _cartdat defined?  (cart data loaded?) */
    case  0: return em.cart_rom ? 1 : 0;
    /*  1 – _cartdat.length / 32768  (number of 32 KB pages) */
    case  1: return em.cart_rom ? 1 : 0;
    /*  2 – read next byte from cart stream */
    case  2:
        return (em.cart_rom && em.cart_rom_pos < 32768)
               ? (int32_t)(uint8_t)em.cart_rom[em.cart_rom_pos++] : 0;
    /*  3 – ciii = a0; iii = 0  (start reading cart name at index a0) */
    case  3: em.cart_name_pos = 0; return 0;
    /*  4 – return next char of active cart name */
    case  4: {
        if (!em.cart_name) return 0;
        size_t n = strlen(em.cart_name);
        return (em.cart_name_pos < n)
               ? (int32_t)(uint8_t)em.cart_name[em.cart_name_pos++] : 0;
    }
    /*  5 – history.pushState (no-op) */
    case  5: return 0;
    /*  6 – set up Module.pico8Reset / pico8ToggleSound … (no-op) */
    case  6: return 0;
    /*  7 – mount IndexedDB filesystem (no-op) */
    case  7: return 0;
    /*  8 – is "widget.php" deployment? → no */
    case  8: return 0;
    /*  9 – is "pico-8.php" deployment? → no */
    case  9: return 0;
    /* 10 – update pico8_state fields (no-op) */
    case 10: return 0;
    /* 11 – consume and return codo_command → 0 (none) */
    case 11: return 0;
    /* 12 – consume and return codo_command_p → 0 */
    case 12: return 0;
    /* 13 – button_i = 0 (reset button iterator) */
    case 13: em.button_i = 0; return 0;
    /* 14 – return next button state word; -1 when exhausted */
    case 14:
        return (em.button_i < 2) ? (int32_t)em.buttons[em.button_i++] : -1;
    /* 15 – gamepad count → 1 (player 1 always present) */
    case 15: return 1;
    /* 16 – on_module_load callback (no-op) */
    case 16: return 0;
    /* 17 – download_browser_file (no-op) */
    case 17: return 0;
    /* 18 – display p8img overlay (no-op) */
    case 18: return 0;
    /* 19 – p8_dropped_cart → NULL (no drag-and-drop) */
    case 19: return 0;
    /* 20 – p8_dropped_cart_name → NULL */
    case 20: return 0;
    /* 21 – system_messages.push (no-op) */
    case 21: return 0;
    /* 22 – window.location.hostname → NULL */
    case 22: return 0;
    /* 23 – pico8_gpio write (no-op) */
    case 23: return 0;
    /* 24 – pico8_gpio read → 0 */
    case 24: return 0;
    /* 25 – FS.syncfs (no-op) */
    case 25: return 0;
    /* 26 – codo_mounted_filesystem → pretend mounted so PICO-8 proceeds */
    case 26: return 1;
    /* 27 – p8_touch_detected → 0 (no touchscreen) */
    case 27: return 0;
    /* 28 – document.hidden → 0 (always visible) */
    case 28: return 0;
    /* 29 – init keydown listener (no-op) */
    case 29: return 0;
    /* 30 – init mousedown listener (no-op) */
    case 30: return 0;
    /* 31 – init wheel listener (no-op) */
    case 31: return 0;
    /* 32 – audio_init_webaudio (no-op; audio handled separately) */
    case 32: return 0;
    /* 33 – pointer lock active → 0 */
    case 33: return 0;
    /* 34 – pico8_mouse defined → 0 */
    case 34: return 0;
    /* 35 – pico8_mouse[0] (x) → 0 */
    case 35: return 0;
    /* 36 – pico8_mouse[1] (y) → 0 */
    case 36: return 0;
    /* 37 – codo_key_buffer non-empty → 0 */
    case 37: return 0;
    /* 38 – dequeue key → 0 */
    case 38: return 0;
    /* 39 – wheel dx → 0 */
    case 39: return 0;
    /* 40 – wheel dy → 0 */
    case 40: return 0;
    /* 41 – has focus → 1 (always focused) */
    case 41: return 1;
    /* 42 – clicked_outside → 0 */
    case 42: return 0;
    /* 43..56 – textarea / string helpers (no-op) */
    default: return 0;
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Emscripten runtime – misc
 * ═══════════════════════════════════════════════════════════════════════════ */

/* env.abort (func (i)->()) */
static void em_abort(wasm_exec_env_t exec_env, int32_t code) {
    (void)exec_env;
    SDL_LogCritical(0, "emrt: abort(%d)", code);
    wasm_runtime_set_exception(em.inst, "abort");
}

/* env.setTempRet0 (func (i)->()) */
static void em_set_temp_ret0(wasm_exec_env_t exec_env, int32_t v) {
    (void)exec_env; em.temp_ret0 = v;
}

/* env.getTempRet0 (func ()->(i)) */
static int32_t em_get_temp_ret0(wasm_exec_env_t exec_env) {
    (void)exec_env; return em.temp_ret0;
}

/* env._abort (func ()->()) */
static void em_cabort(wasm_exec_env_t exec_env) {
    (void)exec_env;
    SDL_LogCritical(0, "emrt: _abort()");
    wasm_runtime_set_exception(em.inst, "abort");
}

/* env._exit (func (i)->()) */
static void em_exit(wasm_exec_env_t exec_env, int32_t status) {
    (void)exec_env;
    SDL_LogInfo(0, "emrt: _exit(%d)", status);
    wasm_runtime_set_exception(em.inst, "exit");
}

/* env.___lock / env.___unlock (func (i)->()) */
static void em_lock  (wasm_exec_env_t e, int32_t m) { (void)e; (void)m; }
static void em_unlock(wasm_exec_env_t e, int32_t m) { (void)e; (void)m; }

/* env.___setErrNo (func (i)->()) */
static void em_set_errno(wasm_exec_env_t exec_env, int32_t v) {
    wasm_function_inst_t fn =
        wasm_runtime_lookup_function(em.inst, "___errno_location");
    if (!fn) return;
    uint32_t ret[1] = {0};
    wasm_runtime_call_wasm(exec_env, fn, 0, ret);
    if (ret[0]) wri32(ret[0], v);
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Emscripten heap / memory
 * ═══════════════════════════════════════════════════════════════════════════ */

/* env._emscripten_get_heap_size (func ()->(i)) */
static int32_t em_get_heap_size(wasm_exec_env_t exec_env) {
    (void)exec_env;
    wasm_memory_inst_t m = wasm_runtime_get_default_memory(em.inst);
    if (!m) return 0;
    return (int32_t)(wasm_memory_get_cur_page_count(m) * 65536u);
}

/* env._emscripten_memcpy_big (func (iii)->(i)) */
static int32_t em_memcpy_big(wasm_exec_env_t exec_env,
                              int32_t dest, int32_t src, int32_t n) {
    (void)exec_env;
    if (n > 0) memmove(wptr((uint32_t)dest), wptr((uint32_t)src), (size_t)n);
    return dest;
}

/* env._emscripten_resize_heap (func (i)->(i)) */
static int32_t em_resize_heap(wasm_exec_env_t exec_env, int32_t req) {
    (void)exec_env; (void)req;
    SDL_LogWarn(0, "emrt: _emscripten_resize_heap denied");
    return 0;
}

/* env.abortOnCannotGrowMemory (func (i)->(i)) */
static int32_t em_abort_grow(wasm_exec_env_t exec_env, int32_t req) {
    (void)exec_env; (void)req;
    SDL_LogError(0, "emrt: abortOnCannotGrowMemory");
    wasm_runtime_set_exception(em.inst, "OOM");
    return 0;
}

/* env._emscripten_run_script (func (i)->()) */
static void em_run_script(wasm_exec_env_t exec_env, int32_t ptr) {
    (void)exec_env;
    SDL_LogWarn(0, "emrt: _emscripten_run_script(\"%s\") ignored",
                wstr((uint32_t)ptr));
}

/* ═══════════════════════════════════════════════════════════════════════════
 * ASM_CONST wrappers
 * ═══════════════════════════════════════════════════════════════════════════ */

static int32_t em_asm_i(wasm_exec_env_t e, int32_t c)
    { (void)e; return asm_const(c, 0,0,0,0,0,0,0,0); }

static int32_t em_asm_ii(wasm_exec_env_t e, int32_t c, int32_t a0)
    { (void)e; return asm_const(c, a0, 0,0,0,0,0,0,0); }

static int32_t em_asm_iii(wasm_exec_env_t e, int32_t c, int32_t a0, int32_t a1)
    { (void)e; return asm_const(c, a0, a1, 0,0,0,0,0,0); }

static int32_t em_asm_iiiii(wasm_exec_env_t e,
                             int32_t c, int32_t a0, int32_t a1,
                             int32_t a2, int32_t a3)
    { (void)e; return asm_const(c, a0, a1, a2, a3, 0,0,0,0); }

static int32_t em_asm_iiiiiii(wasm_exec_env_t e,
                               int32_t c, int32_t a0, int32_t a1, int32_t a2,
                               int32_t a3, int32_t a4, int32_t a5)
    { (void)e; return asm_const(c, a0, a1, a2, a3, a4, a5, 0, 0); }

static int32_t em_asm_iiiiiiiii(wasm_exec_env_t e,
                                 int32_t c, int32_t a0, int32_t a1, int32_t a2,
                                 int32_t a3, int32_t a4, int32_t a5,
                                 int32_t a6, int32_t a7)
    { (void)e; return asm_const(c, a0, a1, a2, a3, a4, a5, a6, a7); }

/* ═══════════════════════════════════════════════════════════════════════════
 * SDL 1.2 compatibility shim
 * ═══════════════════════════════════════════════════════════════════════════ */

#define SURF_OFF_FLAGS    0
#define SURF_OFF_FORMAT   4
#define SURF_OFF_W        8
#define SURF_OFF_H       12
#define SURF_OFF_PITCH   16
#define SURF_OFF_PIXELS  20
#define SURF_OFF_CLIP_W  36
#define SURF_OFF_CLIP_H  40
#define SURF_SIZE        60
#define PIXFMT_SIZE      44
#define PX_W            128
#define PX_H            128
#define PX_BYTES        (PX_W * PX_H * 4)   /* 65 536 bytes of RGBA32 pixels */

static void    em_sdl_clear_error(wasm_exec_env_t e) { (void)e; }
static void    em_sdl_lock_audio (wasm_exec_env_t e) { (void)e; }
static void    em_sdl_unlock_audio(wasm_exec_env_t e){ (void)e; }

static int32_t em_sdl_get_error(wasm_exec_env_t e) { (void)e; return 0; }

static int32_t em_sdl_get_mod_state(wasm_exec_env_t e) { (void)e; return 0; }

static int32_t em_sdl_get_mouse_state(wasm_exec_env_t exec_env,
                                       int32_t x, int32_t y) {
    (void)exec_env;
    if (x) wri32((uint32_t)x, 0);
    if (y) wri32((uint32_t)y, 0);
    return 0;
}

static int32_t em_sdl_get_ticks(wasm_exec_env_t e) {
    (void)e;
    return (int32_t)(SDL_GetTicks() - em.sdl_start_ms);
}

static void em_sdl_get_window_size(wasm_exec_env_t exec_env,
                                   int32_t window,
                                   int32_t w_ptr, int32_t h_ptr) {
    (void)exec_env; (void)window;
    if (w_ptr) wri32((uint32_t)w_ptr, PX_W);
    if (h_ptr) wri32((uint32_t)h_ptr, PX_H);
}

static int32_t em_sdl_init(wasm_exec_env_t exec_env, int32_t flags) {
    (void)exec_env; (void)flags;
    em.sdl_start_ms = SDL_GetTicks();
    return 0;
}

static int32_t em_sdl_lock_surface(wasm_exec_env_t exec_env, int32_t surf) {
    (void)exec_env;
    if (em.has_surface && (uint32_t)surf == em.screen_surf && em.screen_pixels)
        wri32(em.screen_surf + SURF_OFF_PIXELS, (int32_t)em.screen_pixels);
    return 0;
}

static int32_t em_sdl_poll_event(wasm_exec_env_t exec_env, int32_t ptr) {
    (void)exec_env; (void)ptr;
    return 0; /* PICO-8 polls input via ASM_CONST, not SDL events */
}

/*
 * _SDL_SetVideoMode – allocate the screen surface in WASM linear memory.
 *
 * Uses wasm_runtime_module_malloc so that the WASM module's own malloc
 * book-keeping stays consistent.  Stores the surface and pixel-buffer WASM
 * addresses in module state for LockSurface / UnlockSurface.
 */
static int32_t em_sdl_set_video_mode(wasm_exec_env_t exec_env,
                                      int32_t w, int32_t h,
                                      int32_t depth, int32_t flags) {
    (void)exec_env; (void)depth;

    void *surf_nat = NULL;
    uint64_t surf_wasm = wasm_runtime_module_malloc(em.inst, SURF_SIZE, &surf_nat);
    if (!surf_wasm) {
        SDL_LogError(0, "emrt: SDL_SetVideoMode – surface alloc failed");
        return 0;
    }
    memset(surf_nat, 0, SURF_SIZE);

    void *fmt_nat = NULL;
    uint64_t fmt_wasm = wasm_runtime_module_malloc(em.inst, PIXFMT_SIZE, &fmt_nat);
    if (!fmt_wasm) {
        wasm_runtime_module_free(em.inst, surf_wasm);
        SDL_LogError(0, "emrt: SDL_SetVideoMode – fmt alloc failed");
        return 0;
    }
    memset(fmt_nat, 0, PIXFMT_SIZE);

    void *px_nat = NULL;
    uint64_t px_wasm = wasm_runtime_module_malloc(em.inst, PX_BYTES, &px_nat);
    if (!px_wasm) {
        wasm_runtime_module_free(em.inst, fmt_wasm);
        wasm_runtime_module_free(em.inst, surf_wasm);
        SDL_LogError(0, "emrt: SDL_SetVideoMode – pixel buffer alloc failed");
        return 0;
    }
    memset(px_nat, 0, PX_BYTES);

    wri32((uint32_t)surf_wasm + SURF_OFF_FLAGS,  flags);
    wri32((uint32_t)surf_wasm + SURF_OFF_FORMAT, (int32_t)fmt_wasm);
    wri32((uint32_t)surf_wasm + SURF_OFF_W,      w);
    wri32((uint32_t)surf_wasm + SURF_OFF_H,      h);
    wri32((uint32_t)surf_wasm + SURF_OFF_PITCH,  w * 4);
    wri32((uint32_t)surf_wasm + SURF_OFF_PIXELS, (int32_t)px_wasm);
    wri32((uint32_t)surf_wasm + SURF_OFF_CLIP_W, w);
    wri32((uint32_t)surf_wasm + SURF_OFF_CLIP_H, h);

    em.screen_surf   = (uint32_t)surf_wasm;
    em.screen_pixels = (uint32_t)px_wasm;
    em.has_surface   = true;

    SDL_LogDebug(0, "emrt: SDL_SetVideoMode(%d,%d) surf=%u px=%u",
                 w, h, em.screen_surf, em.screen_pixels);
    return (int32_t)surf_wasm;
}

/*
 * _SDL_UnlockSurface – blit the PICO-8 framebuffer into the SDL3 texture.
 *
 * PICO-8 has already written 128×128 RGBA32 pixels into the WASM pixel
 * buffer.  We copy them row-by-row into the streaming SDL3 texture so
 * picow.c can render it with SDL_RenderTexture.
 *
 * Pixel format: WASM stores [R,G,B,A] bytes = SDL_PIXELFORMAT_RGBA32 ✓
 */
static void em_sdl_unlock_surface(wasm_exec_env_t exec_env, int32_t surf) {
    (void)exec_env;
    if (!em.has_surface || (uint32_t)surf != em.screen_surf) return;
    if (!em.fb_texture) return;

    int32_t px_wasm = rdi32(em.screen_surf + SURF_OFF_PIXELS);
    if (!px_wasm) return;

    const uint8_t *src = (const uint8_t *)wptr((uint32_t)px_wasm);

    void *dst_raw;
    int   dst_pitch;
    if (!SDL_LockTexture(em.fb_texture, NULL, &dst_raw, &dst_pitch)) {
        SDL_LogError(0, "emrt: SDL_LockTexture: %s", SDL_GetError());
        return;
    }
    uint8_t *dst = (uint8_t *)dst_raw;
    for (int y = 0; y < PX_H; y++)
        memcpy(dst + y * dst_pitch, src + y * (PX_W * 4), PX_W * 4);
    SDL_UnlockTexture(em.fb_texture);
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Main-loop support
 * ═══════════════════════════════════════════════════════════════════════════ */

/*
 * _emscripten_set_main_loop (func (iii)->())
 *
 * Stores the WASM function-table index that the PICO-8 game loop will be
 * called through on every frame.  If simulateInfiniteLoop is set (as it
 * always is for PICO-8) we set a WASM exception so that _main returns
 * immediately; the caller (emrt_start) clears it.
 */
static void em_set_main_loop(wasm_exec_env_t exec_env,
                              int32_t func, int32_t fps,
                              int32_t simulate_infinite_loop) {
    (void)exec_env; (void)fps;
    em.loop_func = (uint32_t)func;
    em.has_loop  = true;
    SDL_LogDebug(0, "emrt: _emscripten_set_main_loop(func=%d fps=%d)", func, fps);
    if (simulate_infinite_loop)
        wasm_runtime_set_exception(em.inst, "SimulateInfiniteLoop");
}

/* ═══════════════════════════════════════════════════════════════════════════
 * invoke_vii – exception-safe indirect call
 * ═══════════════════════════════════════════════════════════════════════════ */

/*
 * env.invoke_vii (func (iii)->())
 *
 * Emscripten wraps every indirect call that might cross a setjmp boundary
 * inside an invoke_* helper.  On longjmp the inner call throws; we call
 * _setThrew so the setjmp site can detect the jump, then continue.
 */
static void em_invoke_vii(wasm_exec_env_t exec_env,
                           int32_t index, int32_t a1, int32_t a2) {
    uint32_t argv[2] = {(uint32_t)a1, (uint32_t)a2};
    if (!wasm_runtime_call_indirect(exec_env, (uint32_t)index, 2, argv)) {
        wasm_runtime_clear_exception(em.inst);
        wasm_function_inst_t fn =
            wasm_runtime_lookup_function(em.inst, "_setThrew");
        if (fn) {
            uint32_t st[2] = {1, 0};
            wasm_runtime_call_wasm(exec_env, fn, 2, st);
        }
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Environment
 * ═══════════════════════════════════════════════════════════════════════════ */

/*
 * env.___buildEnvironment (func (i)->())
 *
 * The "environ" argument is the WASM address of the module's __environ
 * variable (a char**).  We write a small "KEY=VALUE\0" pool and a
 * NULL-terminated pointer array into WASM memory, then store the array
 * address at *environ.
 */
static void em_build_environment(wasm_exec_env_t exec_env, int32_t environ) {
    (void)exec_env;

    static const char *const env_kv[] = {
        "USER=picow",
        "HOME=/",
        "PATH=/",
        "LANG=C.UTF-8",
        NULL,
    };

    int n = 0;
    size_t pool_size = 0;
    for (const char *const *s = env_kv; *s; s++) {
        pool_size += strlen(*s) + 1;
        n++;
    }
    if (!pool_size) pool_size = 1;

    void *pool_nat = NULL;
    uint64_t pool_wasm =
        wasm_runtime_module_malloc(em.inst, pool_size, &pool_nat);

    void *arr_nat = NULL;
    uint64_t arr_wasm =
        wasm_runtime_module_malloc(em.inst, (uint64_t)(n + 1) * 4, &arr_nat);

    if (!pool_wasm || !arr_wasm) {
        if (environ) wri32((uint32_t)environ, 0);
        return;
    }

    char    *pool_p  = (char    *)pool_nat;
    uint32_t pool_off = (uint32_t)pool_wasm;
    uint32_t *arr_p  = (uint32_t *)arr_nat;

    for (int i = 0; i < n; i++) {
        size_t len = strlen(env_kv[i]) + 1;
        memcpy(pool_p, env_kv[i], len);
        arr_p[i]  = pool_off;
        pool_p   += len;
        pool_off += (uint32_t)len;
    }
    arr_p[n] = 0; /* NULL terminator */

    if (environ) wri32((uint32_t)environ, (int32_t)arr_wasm);
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Syscalls
 *
 * PICO-8 uses Emscripten's ___syscall* wrappers with Linux-compatible
 * numbers.  The varargs block for each is laid out as:
 *   [arg0_i32][arg1_i32]…  at the WASM address passed as the second param.
 *
 * Virtual FD table:
 *   0  stdin  – EOF
 *   1  stdout – forwarded to stdout
 *   2  stderr – forwarded to stderr
 *   3  pico8.data.pod – served from the pico8_data_pod sysroot blob
 * ═══════════════════════════════════════════════════════════════════════════ */

/* writev (syscall 146) */
static int32_t em_syscall146(wasm_exec_env_t exec_env,
                              int32_t which, int32_t varargs) {
    (void)exec_env; (void)which;
    uint32_t va = (uint32_t)varargs;
    int32_t fd     = varead(&va);
    int32_t iov    = varead(&va);
    int32_t iovcnt = varead(&va);

    int32_t total = 0;
    for (int i = 0; i < iovcnt; i++) {
        uint32_t entry = (uint32_t)iov + (uint32_t)i * 8;
        int32_t  base  = rdi32(entry);
        int32_t  len   = rdi32(entry + 4);
        if (len <= 0) continue;
        if (fd == 1 || fd == 2)
            fwrite(wptr((uint32_t)base), 1, (size_t)len,
                   fd == 2 ? stderr : stdout);
        total += len;
    }
    return total;
}

/* readv (syscall 145) */
static int32_t em_syscall145(wasm_exec_env_t exec_env,
                              int32_t which, int32_t varargs) {
    (void)exec_env; (void)which;
    uint32_t va = (uint32_t)varargs;
    int32_t fd     = varead(&va);
    int32_t iov    = varead(&va);
    int32_t iovcnt = varead(&va);

    if (fd != 3 || !em.fd3_open) return 0; /* EOF */

    const uint8_t *data = pico8_data_pod.data;
    size_t         size = pico8_data_pod.len;
    int32_t total = 0;

    for (int i = 0; i < iovcnt; i++) {
        uint32_t entry  = (uint32_t)iov + (uint32_t)i * 8;
        int32_t  base   = rdi32(entry);
        int32_t  len    = rdi32(entry + 4);
        if (len <= 0) continue;

        size_t avail = (em.fd3_pos < size) ? (size - em.fd3_pos) : 0;
        size_t n     = ((size_t)len < avail) ? (size_t)len : avail;
        if (n) {
            memcpy(wptr((uint32_t)base), data + em.fd3_pos, n);
            em.fd3_pos += n;
        }
        total += (int32_t)n;
        if (n < (size_t)len) break; /* short read = EOF */
    }
    return total;
}

/* lseek (syscall 140) */
static int32_t em_syscall140(wasm_exec_env_t exec_env,
                              int32_t which, int32_t varargs) {
    (void)exec_env; (void)which;
    uint32_t va = (uint32_t)varargs;
    int32_t fd          = varead(&va);
    int32_t offset_high = varead(&va);
    int32_t offset_low  = varead(&va);
    int32_t result_ptr  = varead(&va);
    int32_t whence      = varead(&va);

    if (fd != 3 || !em.fd3_open) return -9; /* EBADF */
    if (offset_high != 0 && !(offset_high == -1 && offset_low < 0))
        return -75; /* EOVERFLOW */

    size_t size = pico8_data_pod.len;
    int64_t new_pos;
    switch (whence) {
    case 0: new_pos = (int64_t)offset_low; break;                          /* SET */
    case 1: new_pos = (int64_t)em.fd3_pos + offset_low; break;             /* CUR */
    case 2: new_pos = (int64_t)size + offset_low; break;                   /* END */
    default: return -22; /* EINVAL */
    }
    if (new_pos < 0)              new_pos = 0;
    if ((size_t)new_pos > size)   new_pos = (int64_t)size;
    em.fd3_pos = (size_t)new_pos;

    if (result_ptr) {
        wri32((uint32_t)result_ptr,     (int32_t)((uint64_t)em.fd3_pos & 0xFFFFFFFF));
        wri32((uint32_t)result_ptr + 4, 0);
    }
    return 0;
}

/* open (syscall 5) */
static int32_t em_syscall5(wasm_exec_env_t exec_env,
                            int32_t which, int32_t varargs) {
    (void)exec_env; (void)which;
    uint32_t va       = (uint32_t)varargs;
    int32_t  path_off = varead(&va);

    SDL_LogDebug(0, "emrt: open(\"%s\")", wstr((uint32_t)path_off));
    if (em.fd3_open) return -24; /* EMFILE */
    em.fd3_open = true;
    em.fd3_pos  = 0;
    return 3;
}

/* close (syscall 6) */
static int32_t em_syscall6(wasm_exec_env_t exec_env,
                            int32_t which, int32_t varargs) {
    (void)exec_env; (void)which;
    uint32_t va = (uint32_t)varargs;
    int32_t fd = varead(&va);
    if (fd == 3 && em.fd3_open) { em.fd3_open = false; em.fd3_pos = 0; return 0; }
    return (fd >= 0 && fd <= 2) ? 0 : -9; /* EBADF */
}

/* ioctl (syscall 54) */
static int32_t em_syscall54(wasm_exec_env_t exec_env,
                             int32_t which, int32_t varargs) {
    (void)exec_env; (void)which;
    uint32_t va = (uint32_t)varargs;
    int32_t fd = varead(&va);
    int32_t op = varead(&va);

    if (fd < 0 || fd > 2) return -9; /* EBADF */
    switch (op) {
    case 21509: case 21505: return 0;
    case 21510: case 21511: case 21512:
    case 21506: case 21507: case 21508: return 0;
    case 21519: { int32_t argp = varead(&va); if (argp) wri32((uint32_t)argp, 0); return 0; }
    case 21523: case 21524: return 0;
    default: return -22; /* EINVAL */
    }
}

/* stat64 (syscall 195) */
static int32_t em_syscall195(wasm_exec_env_t exec_env,
                              int32_t which, int32_t varargs) {
    (void)exec_env; (void)which; (void)varargs;
    return -2; /* ENOENT */
}

/* getdents64 (syscall 220) */
static int32_t em_syscall220(wasm_exec_env_t exec_env,
                              int32_t which, int32_t varargs) {
    (void)exec_env; (void)which; (void)varargs;
    return 0;
}

/* fcntl64 (syscall 221) */
static int32_t em_syscall221(wasm_exec_env_t exec_env,
                              int32_t which, int32_t varargs) {
    (void)exec_env; (void)which;
    uint32_t va  = (uint32_t)varargs;
    (void)varead(&va); /* fd */
    int32_t cmd = varead(&va);
    switch (cmd) {
    case 0: case 1: case 2: return 0;
    case 3: return 0; /* F_GETFL */
    case 4: return 0; /* F_SETFL */
    default: return -22;
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Time functions
 * ═══════════════════════════════════════════════════════════════════════════ */

static int32_t em_time(wasm_exec_env_t exec_env, int32_t ptr) {
    (void)exec_env;
    int32_t t = (int32_t)time(NULL);
    if (ptr) wri32((uint32_t)ptr, t);
    return t;
}

/* Write a host struct tm into the WASM tm buffer (11 × i32 = 44 bytes). */
static void write_tm(const struct tm *t, uint32_t wasm_ptr) {
    wri32(wasm_ptr +  0, t->tm_sec);
    wri32(wasm_ptr +  4, t->tm_min);
    wri32(wasm_ptr +  8, t->tm_hour);
    wri32(wasm_ptr + 12, t->tm_mday);
    wri32(wasm_ptr + 16, t->tm_mon);
    wri32(wasm_ptr + 20, t->tm_year);
    wri32(wasm_ptr + 24, t->tm_wday);
    wri32(wasm_ptr + 28, t->tm_yday);
    wri32(wasm_ptr + 32, t->tm_isdst);
    wri32(wasm_ptr + 36, 0); /* tm_gmtoff */
    wri32(wasm_ptr + 40, 0); /* tm_zone (NULL) */
}

static int32_t em_gmtime(wasm_exec_env_t exec_env, int32_t tp) {
    (void)exec_env;
    if (!em.tm_wasm) return 0;
    time_t t = (time_t)rdi32((uint32_t)tp);
    struct tm r; gmtime_r(&t, &r);
    write_tm(&r, em.tm_wasm);
    return (int32_t)em.tm_wasm;
}

static int32_t em_localtime(wasm_exec_env_t exec_env, int32_t tp) {
    (void)exec_env;
    if (!em.tm_wasm) return 0;
    time_t t = (time_t)rdi32((uint32_t)tp);
    struct tm r; localtime_r(&t, &r);
    write_tm(&r, em.tm_wasm);
    return (int32_t)em.tm_wasm;
}

static int32_t em_strftime(wasm_exec_env_t exec_env,
                            int32_t s, int32_t maxsize,
                            int32_t format, int32_t tm_ptr) {
    (void)exec_env;
    if (!s || !format || maxsize <= 0) return 0;
    struct tm t = {0};
    t.tm_sec   = rdi32((uint32_t)tm_ptr +  0);
    t.tm_min   = rdi32((uint32_t)tm_ptr +  4);
    t.tm_hour  = rdi32((uint32_t)tm_ptr +  8);
    t.tm_mday  = rdi32((uint32_t)tm_ptr + 12);
    t.tm_mon   = rdi32((uint32_t)tm_ptr + 16);
    t.tm_year  = rdi32((uint32_t)tm_ptr + 20);
    t.tm_wday  = rdi32((uint32_t)tm_ptr + 24);
    t.tm_yday  = rdi32((uint32_t)tm_ptr + 28);
    t.tm_isdst = rdi32((uint32_t)tm_ptr + 32);
    char  *buf = (char *)wptr((uint32_t)s);
    return (int32_t)strftime(buf, (size_t)maxsize, wstr((uint32_t)format), &t);
}

/* ═══════════════════════════════════════════════════════════════════════════
 * longjmp
 * ═══════════════════════════════════════════════════════════════════════════ */

/*
 * env._longjmp (func (ii)->())
 *
 * PICO-8 uses Emscripten's emulated setjmp/longjmp.  longjmp calls
 * _setThrew(env, value) so that _testSetjmp can detect the jump, then sets
 * a WASM exception to unwind back to the enclosing invoke_vii wrapper.
 */
static void em_longjmp(wasm_exec_env_t exec_env,
                       int32_t jmp_env, int32_t value) {
    wasm_function_inst_t fn =
        wasm_runtime_lookup_function(em.inst, "_setThrew");
    if (fn) {
        uint32_t argv[2] = {(uint32_t)jmp_env, (uint32_t)(value ? value : 1)};
        wasm_runtime_call_wasm(exec_env, fn, 2, argv);
        wasm_runtime_clear_exception(em.inst);
    }
    wasm_runtime_set_exception(em.inst, "longjmp");
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Async HTTP (no-op)
 * ═══════════════════════════════════════════════════════════════════════════ */

static void em_async_wget_data(wasm_exec_env_t exec_env,
                                int32_t url, int32_t arg,
                                int32_t onload, int32_t onerror) {
    (void)onload;
    SDL_LogWarn(0, "emrt: _emscripten_async_wget_data(\"%s\") ignored",
                wstr((uint32_t)url));
    if (onerror) {
        uint32_t argv[1] = {(uint32_t)arg};
        wasm_runtime_call_indirect(exec_env, (uint32_t)onerror, 1, argv);
        wasm_runtime_clear_exception(em.inst);
    }
}

/* ═══════════════════════════════════════════════════════════════════════════
 * Native symbol table
 * ═══════════════════════════════════════════════════════════════════════════ */

static NativeSymbol native_symbols[] = {
    /* ── Emscripten runtime ── */
    {"abort",                         em_abort,            "(i)"},
    {"setTempRet0",                    em_set_temp_ret0,    "(i)"},
    {"getTempRet0",                    em_get_temp_ret0,    "()i"},
    {"invoke_vii",                     em_invoke_vii,       "(iii)"},

    /* ── SDL 1.2 compat ── */
    {"_SDL_ClearError",                em_sdl_clear_error,    "()"},
    {"_SDL_GetError",                  em_sdl_get_error,      "()i"},
    {"_SDL_GetModState",               em_sdl_get_mod_state,  "()i"},
    {"_SDL_GetMouseState",             em_sdl_get_mouse_state,"(ii)i"},
    {"_SDL_GetTicks",                  em_sdl_get_ticks,      "()i"},
    {"_SDL_GetWindowSize",             em_sdl_get_window_size,"(iii)"},
    {"_SDL_Init",                      em_sdl_init,           "(i)i"},
    {"_SDL_LockAudio",                 em_sdl_lock_audio,     "()"},
    {"_SDL_LockSurface",               em_sdl_lock_surface,   "(i)i"},
    {"_SDL_PollEvent",                 em_sdl_poll_event,     "(i)i"},
    {"_SDL_SetVideoMode",              em_sdl_set_video_mode, "(iiii)i"},
    {"_SDL_UnlockAudio",               em_sdl_unlock_audio,   "()"},
    {"_SDL_UnlockSurface",             em_sdl_unlock_surface, "(i)"},

    /* ── Emscripten environment ── */
    {"___buildEnvironment",            em_build_environment,  "(i)"},
    {"___lock",                        em_lock,               "(i)"},
    {"___setErrNo",                    em_set_errno,          "(i)"},
    {"___unlock",                      em_unlock,             "(i)"},

    /* ── Syscalls ── */
    {"___syscall5",                    em_syscall5,           "(ii)i"},
    {"___syscall6",                    em_syscall6,           "(ii)i"},
    {"___syscall54",                   em_syscall54,          "(ii)i"},
    {"___syscall140",                  em_syscall140,         "(ii)i"},
    {"___syscall145",                  em_syscall145,         "(ii)i"},
    {"___syscall146",                  em_syscall146,         "(ii)i"},
    {"___syscall195",                  em_syscall195,         "(ii)i"},
    {"___syscall220",                  em_syscall220,         "(ii)i"},
    {"___syscall221",                  em_syscall221,         "(ii)i"},

    /* ── C stdlib ── */
    {"_abort",                         em_cabort,             "()"},
    {"_exit",                          em_exit,               "(i)"},
    {"_longjmp",                       em_longjmp,            "(ii)"},

    /* ── ASM_CONSTS ── */
    {"_emscripten_asm_const_i",        em_asm_i,              "(i)i"},
    {"_emscripten_asm_const_ii",       em_asm_ii,             "(ii)i"},
    {"_emscripten_asm_const_iii",      em_asm_iii,            "(iii)i"},
    {"_emscripten_asm_const_iiiii",    em_asm_iiiii,          "(iiiii)i"},
    {"_emscripten_asm_const_iiiiiii",  em_asm_iiiiiii,        "(iiiiiii)i"},
    {"_emscripten_asm_const_iiiiiiiii",em_asm_iiiiiiiii,      "(iiiiiiiii)i"},

    /* ── Emscripten APIs ── */
    {"_emscripten_async_wget_data",    em_async_wget_data,    "(iiii)"},
    {"_emscripten_get_heap_size",      em_get_heap_size,      "()i"},
    {"_emscripten_memcpy_big",         em_memcpy_big,         "(iii)i"},
    {"_emscripten_resize_heap",        em_resize_heap,        "(i)i"},
    {"_emscripten_run_script",         em_run_script,         "(i)"},
    {"_emscripten_set_main_loop",      em_set_main_loop,      "(iii)"},

    /* ── Time ── */
    {"_gmtime",                        em_gmtime,             "(i)i"},
    {"_localtime",                     em_localtime,          "(i)i"},
    {"_strftime",                      em_strftime,           "(iiii)i"},
    {"_time",                          em_time,               "(i)i"},

    /* ── OOM ── */
    {"abortOnCannotGrowMemory",        em_abort_grow,         "(i)i"},
};

/* ═══════════════════════════════════════════════════════════════════════════
 * Public API
 * ═══════════════════════════════════════════════════════════════════════════ */

bool emrt_register_natives(void) {
    uint32_t n = sizeof(native_symbols) / sizeof(native_symbols[0]);
    if (!wasm_runtime_register_natives("env", native_symbols, n)) {
        SDL_LogError(0, "emrt: wasm_runtime_register_natives failed");
        return false;
    }
    return true;
}

bool emrt_link_globals(wasm_module_t module) {
    /*
     * env.DYNAMICTOP_PTR – WASM address of the emulated "brk" pointer.
     * This fixed address (0x30C630) is baked into the PICO-8 binary.
     *
     * env.__table_base – start of the indirect function table = 0.
     *
     * global.NaN / global.Infinity – IEEE-754 special values used by the
     * asm.js-style emitted code.
     */
    static NativeGlobal env_globals[] = {
        {"DYNAMICTOP_PTR", {.kind = WASM_I32, .of = {.i32 = 3199024}}},
        {"__table_base",   {.kind = WASM_I32, .of = {.i32 = 0}}},
    };
    static NativeGlobal global_globals[] = {
        {"NaN",      {.kind = WASM_F64, .of = {.f64 = 0}}}, /* filled below */
        {"Infinity", {.kind = WASM_F64, .of = {.f64 = 0}}},
    };
    /* Compute at runtime to avoid compiler constant-folding warnings. */
    global_globals[0].val.of.f64 = 0.0 / 0.0;    /* NaN      */
    global_globals[1].val.of.f64 = 1.0 / 0.0;    /* Infinity */

    if (!wasm_runtime_link_globals(module, "env",
                                   env_globals,
                                   sizeof env_globals / sizeof env_globals[0])) {
        SDL_LogError(0, "emrt: wasm_runtime_link_globals(env) failed");
        return false;
    }
    if (!wasm_runtime_link_globals(module, "global",
                                   global_globals,
                                   sizeof global_globals / sizeof global_globals[0])) {
        SDL_LogError(0, "emrt: wasm_runtime_link_globals(global) failed");
        return false;
    }
    return true;
}

bool emrt_start(wasm_module_inst_t inst,
                const char *cart_name, const uint8_t *cart_rom,
                SDL_Texture *framebuffer) {
    memset(&em, 0, sizeof em);
    em.inst       = inst;
    em.fb_texture = framebuffer;
    em.cart_name  = cart_name;
    em.cart_rom   = cart_rom;

    /* Create the execution environment with a generous stack. */
    em.exec_env = wasm_runtime_create_exec_env(inst, 256 * 1024);
    if (!em.exec_env) {
        SDL_LogError(0, "emrt: wasm_runtime_create_exec_env failed");
        return false;
    }

    /* Allocate a persistent struct tm for _gmtime / _localtime. */
    em.tm_wasm = (uint32_t)wasm_runtime_module_malloc(inst, 44, NULL);

    /* ── Startup sequence ──────────────────────────────────────────────── */

    /* 1. ___emscripten_environ_constructor() – sets up the C environment. */
    wasm_function_inst_t fn =
        wasm_runtime_lookup_function(inst, "___emscripten_environ_constructor");
    if (fn) {
        wasm_runtime_call_wasm(em.exec_env, fn, 0, NULL);
        wasm_runtime_clear_exception(inst);
    }

    /* 2. _main(0, 0) – runs the PICO-8 init and registers the game loop. */
    fn = wasm_runtime_lookup_function(inst, "_main");
    if (!fn) {
        SDL_LogError(0, "emrt: _main not found");
        return false;
    }
    uint32_t main_args[2] = {0, 0};
    wasm_runtime_call_wasm(em.exec_env, fn, 2, main_args);
    /* _main throws "SimulateInfiniteLoop" after registering the loop. */
    wasm_runtime_clear_exception(inst);

    if (!em.has_loop) {
        SDL_LogError(0, "emrt: _emscripten_set_main_loop was not called");
        return false;
    }
    return true;
}

void emrt_set_buttons(uint8_t player1, uint8_t player2) {
    em.buttons[0] = player1;
    em.buttons[1] = player2;
}

bool emrt_tick(void) {
    if (!em.exec_env || !em.has_loop) return false;

    wasm_runtime_call_indirect(em.exec_env, em.loop_func, 0, NULL);

    const char *ex = wasm_runtime_get_exception(em.inst);
    if (ex) {
        bool is_fatal = (strcmp(ex, "longjmp") != 0 &&
                         strcmp(ex, "SimulateInfiniteLoop") != 0);
        if (is_fatal)
            SDL_LogError(0, "emrt: WASM exception: %s", ex);
        wasm_runtime_clear_exception(em.inst);
        return !is_fatal;
    }
    return true;
}

void emrt_stop(void) {
    if (em.exec_env) {
        wasm_runtime_destroy_exec_env(em.exec_env);
        em.exec_env = NULL;
    }
    memset(&em, 0, sizeof em);
}
