#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <unistd.h>

#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <stb/stbi.h>
#include <wamr/wamr.h>

#include "sysroot.h"

#include "./wamr_test.c"

static void usage(char const *name) {
  // clang-format off
  printf("Usage: %s [-s <sysroot>] [-c <carts>] [-v[v[v]]]\n", name);
  printf("  -c <carts>    Carts directory. Defaults to 'carts'.\n");
  printf("  -v[v[v]]      Increasingly verbose logging.\n");
  // clang-format on
}

struct pw_cart {
  char name[32];
  uint8_t rom[32 * 1024];
};

struct pw_pxtexture {
  SDL_Texture *handle;
  SDL_FRect target;
};

enum pw_button {
  PW_BUTTON_LEFT,
  PW_BUTTON_RIGHT,
  PW_BUTTON_UP,
  PW_BUTTON_DOWN,
  PW_BUTTON_O,
  PW_BUTTON_X,
  PW_BUTTON_MENU,
};

struct pw_gamepad {
  SDL_Gamepad *handle;
  union pw_gamepad_state {
    uint8_t raw;
    struct pw_gamepad_buttons {
      bool left : 1;
      bool right : 1;
      bool up : 1;
      bool down : 1;
      bool o : 1;
      bool x : 1;
      bool menu : 1;
      bool reserved : 1;
    } b;
  } state;
};

enum pw_scene {
  PW_SCENE_CART_SELECTION,
  PW_SCENE_GAME,
};

struct pw_appstate {
  SDL_Window *window;
  SDL_Renderer *renderer;
  struct pw_pxtexture framebuffer;
  struct pw_pxtexture unknown;
  struct pw_pxtexture cartpng;
  struct pw_gamepad gamepads[8];
  struct pw_cart cart;
  char (*carts)[256];
  int ncarts;
  int cartidx;
  int cartidx2;
  wasm_module_t module;
  wasm_module_inst_t instance;
  enum pw_scene scene;
  enum pw_scene scene2;
};

#define FAIL(msg)                                                              \
  (SDL_LogCritical(0, msg ". %s", SDL_GetError()), SDL_APP_FAILURE)
#define FAILF(msg, ...)                                                        \
  (SDL_LogCritical(0, msg ". %s", __VA_ARGS__, SDL_GetError()), SDL_APP_FAILURE)

static bool init_pxtexture(SDL_Renderer *renderer, struct pw_pxtexture *texture,
                           int w, int h) {
  texture->handle = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                      SDL_TEXTUREACCESS_STREAMING, w, h);
  return texture->handle != NULL &&
         SDL_SetTextureScaleMode(texture->handle, SDL_SCALEMODE_NEAREST);
}

static bool update_pxtexture_target(struct pw_pxtexture *texture, int w,
                                    int h) {
  float ww = (float)w, wh = (float)h;
  float fbw, fbh;
  if (!SDL_GetTextureSize(texture->handle, &fbw, &fbh)) {
    return false;
  }

  float scale = SDL_floor(SDL_min(ww / fbw, wh / fbh));
  texture->target.w = scale * fbw;
  texture->target.h = scale * fbh;

  texture->target.x = SDL_floor((ww - texture->target.w) / 2.0);
  texture->target.y = SDL_floor((wh - texture->target.h) / 2.0);

  return true;
}

static bool blit_cart_png(struct pw_pxtexture *texture, uint32_t *png) {
  SDL_Rect region = {0, 0, 160, 205};
  uint32_t *fb;
  int pitch;
  if (!SDL_LockTexture(texture->handle, &region, (void **)&fb, &pitch)) {
    return false;
  }

  // clear the steganographic encoding of the cart data.
  for (size_t i = 0; i < 160 * 205; i++) {
    fb[i] = png[i] & 0xfcfcfcfc;
  }

  SDL_UnlockTexture(texture->handle);
  return true;
}

static uint32_t *load_png(uint8_t const *data, size_t datasize) {
  int x, y, n;
  int ok = stbi_info_from_memory(data, datasize, &x, &y, &n);
  if (!ok || x != 160 || y != 205) {
    return false;
  }

  stbi_uc *image = stbi_load_from_memory(data, datasize, &x, &y, &n, 4);
  if (!image) {
    return false;
  }

  // The desired channels are set to 4, making the STB image library ensure
  // that thre resulting image has exactly 4 8-bit colour channels per pixel;
  // allowing us to treat the image as 160x205 32-bit pixels.
  return (uint32_t *)image;
}

static bool load_cart(struct pw_pxtexture *texture, struct pw_cart *cart,
                      char *file) {
  bool result = false;
  uint32_t *png = NULL;

  SDL_IOStream *rom = SDL_IOFromFile(file, "r");
  if (!rom) {
    goto cleanup;
  }

  Sint64 ssize = SDL_GetIOSize(rom);
  if (ssize < 0) {
    goto cleanup;
  }
  if (ssize > 1024 * 1024) {
    SDL_SetError("cart .png is too large");
    goto cleanup;
  }
  uint8_t data[1024 * 1024];
  size_t size = (size_t)ssize;
  size_t n = SDL_ReadIO(rom, data, size);
  if (n != size) {
    goto cleanup;
  }

  if ((png = load_png(data, size)) == NULL) {
    SDL_SetError("failed to decode cart .png");
    goto cleanup;
  }

  for (size_t i = 0; i < sizeof cart->rom; i++) {
    uint32_t px = png[i];
    cart->rom[i] = ((px >> 18) & 0b11000000) | ((px << 4) & 0b00110000) |
                   ((px >> 6) & 0b00001100) | ((px >> 16) & 0b00000011);
  }

  if (!blit_cart_png(texture, png)) {
    goto cleanup;
  }

  SDL_memset(cart->name, 0, sizeof cart->name); // NOLINT
  char *name = SDL_strrchr(file, '/');
  name = name ? name + 1 : file;
  char *ext = SDL_strrchr(name, '.');
  size_t len = ext ? (size_t)(ext - name + 1) : SDL_strlen(name);
  if (len >= sizeof cart->name) {
    len = sizeof cart->name;
  }
  SDL_strlcpy(cart->name, name, len);

  SDL_LogDebug(0, "loaded cart '%s' as '%s'", file, cart->name);
  result = true;

cleanup:
  SDL_free(png);
  result &= SDL_CloseIO(rom);
  return result;
}

static bool load_unknown_png(struct pw_pxtexture *texture) {
  uint32_t *png = load_png(unknown_p8_png.data, unknown_p8_png.len);
  if (png == NULL) {
    SDL_SetError("failed to decode unknown.p8.png");
    return false;
  }

  bool result = blit_cart_png(texture, png);
  SDL_free(png);

  return result;
}

static void update_gamepad_state(struct pw_appstate *state,
                                 union pw_gamepad_state *gamepad,
                                 enum pw_button button, bool pressed) {
  switch (button) {
  case PW_BUTTON_LEFT:
    gamepad->b.left = pressed;
    break;
  case PW_BUTTON_RIGHT:
    gamepad->b.right = pressed;
    break;
  case PW_BUTTON_UP:
    gamepad->b.up = pressed;
    break;
  case PW_BUTTON_DOWN:
    gamepad->b.down = pressed;
    break;
  case PW_BUTTON_O:
    gamepad->b.o = pressed;
    break;
  case PW_BUTTON_X:
    gamepad->b.x = pressed;
    break;
  case PW_BUTTON_MENU:
    gamepad->b.menu = pressed;
    break;
  }

  if (state->scene == PW_SCENE_CART_SELECTION && state->ncarts > 0 && pressed &&
      gamepad == &state->gamepads[0].state) {
    switch (button) {
    case PW_BUTTON_LEFT:
      state->cartidx2 = SDL_max(0, state->cartidx2 - 1);
      break;
    case PW_BUTTON_RIGHT:
      state->cartidx2 = SDL_min(state->ncarts - 1, state->cartidx2 + 1);
      break;
    case PW_BUTTON_UP:
      state->cartidx2 = SDL_max(0, state->cartidx2 - 10);
      break;
    case PW_BUTTON_DOWN:
      state->cartidx2 = SDL_min(state->ncarts - 1, state->cartidx2 + 10);
      break;
    case PW_BUTTON_O:
    case PW_BUTTON_X:
    case PW_BUTTON_MENU:
      state->scene2 = PW_SCENE_GAME;
      break;
    }
  }
}

static SDL_AppResult update_target_rect(struct pw_appstate *state, int w,
                                        int h) {
  if (!update_pxtexture_target(&state->framebuffer, w, h)) {
    return FAIL("failed to update framebuffer target");
  }
  if (!update_pxtexture_target(&state->unknown, w, h)) {
    return FAIL("failed to update unknown cart target");
  }
  if (!update_pxtexture_target(&state->cartpng, w, h)) {
    return FAIL("failed to update cart target");
  }
  return SDL_APP_CONTINUE;
}

static SDL_AppResult add_gamepad(struct pw_appstate *state,
                                 SDL_GamepadDeviceEvent *event) {
  size_t ngamepads = SDL_arraysize(state->gamepads);

  size_t i;
  for (i = 0; i < ngamepads; i++) {
    if (state->gamepads[i].handle == NULL) {
      break;
    }
  }

  if (i >= ngamepads) {
    return SDL_APP_CONTINUE;
  }

  SDL_Gamepad *gamepad = SDL_OpenGamepad(event->which);
  if (gamepad == NULL) {
    return FAIL("failed to open gamepad");
  }

  SDL_LogDebug(0, "connected gamepad for player %zu", i + 1);
  state->gamepads[i].handle = gamepad;
  return SDL_APP_CONTINUE;
}

static SDL_AppResult remove_gamepad(struct pw_appstate *state,
                                    SDL_GamepadDeviceEvent *event) {
  size_t ngamepads = SDL_arraysize(state->gamepads);
  for (size_t i = 0; i < ngamepads; i++) {
    if (SDL_GetGamepadID(state->gamepads[i].handle) == event->which) {
      SDL_CloseGamepad(state->gamepads[i].handle);
      SDL_LogDebug(0, "disconnected gamepad for player %zu", i + 1);
      state->gamepads[i].state.raw = 0;
      break;
    }
  }
  return SDL_APP_CONTINUE;
}

static union pw_gamepad_state *get_gamepad_state(struct pw_appstate *state,
                                                 SDL_JoystickID id) {
  size_t ngamepads = SDL_arraysize(state->gamepads);
  for (size_t i = 0; i < ngamepads; i++) {
    if (SDL_GetGamepadID(state->gamepads[i].handle) == id) {
      return &state->gamepads[i].state;
    }
  }
  return NULL;
}

static SDL_AppResult handle_axis(struct pw_appstate *state,
                                 SDL_GamepadAxisEvent *event) {
  union pw_gamepad_state *gamepad = get_gamepad_state(state, event->which);
  if (gamepad == NULL) {
    return SDL_APP_CONTINUE;
  }

  bool minus = event->value < -10000;
  bool plus = event->value > 10000;

  switch (event->axis) {
  case SDL_GAMEPAD_AXIS_LEFTX:
    update_gamepad_state(state, gamepad, PW_BUTTON_LEFT, minus);
    update_gamepad_state(state, gamepad, PW_BUTTON_RIGHT, plus);
    break;
  case SDL_GAMEPAD_AXIS_LEFTY:
    update_gamepad_state(state, gamepad, PW_BUTTON_UP, minus);
    update_gamepad_state(state, gamepad, PW_BUTTON_DOWN, plus);
    break;
  }

  // We also update the gamepad for player 2, which receives
  // keypresses from the player 1's device to make playing games like
  // POOM more fun.
  if (gamepad == &state->gamepads[0].state &&
      state->gamepads[1].handle == NULL) {
    gamepad++;
    switch (event->axis) {
    case SDL_GAMEPAD_AXIS_RIGHTX:
      update_gamepad_state(state, gamepad, PW_BUTTON_LEFT, minus);
      update_gamepad_state(state, gamepad, PW_BUTTON_RIGHT, plus);
      break;
    case SDL_GAMEPAD_AXIS_RIGHTY:
      update_gamepad_state(state, gamepad, PW_BUTTON_UP, minus);
      update_gamepad_state(state, gamepad, PW_BUTTON_DOWN, plus);
      break;
    case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
      update_gamepad_state(state, gamepad, PW_BUTTON_O, plus);
      break;
    case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER:
      update_gamepad_state(state, gamepad, PW_BUTTON_X, plus);
      break;
    }
  }

  return SDL_APP_CONTINUE;
}

static SDL_AppResult handle_button(struct pw_appstate *state,
                                   SDL_GamepadButtonEvent *event) {
  union pw_gamepad_state *gamepad = get_gamepad_state(state, event->which);
  if (gamepad == NULL) {
    return SDL_APP_CONTINUE;
  }

  switch (event->button) {
  case SDL_GAMEPAD_BUTTON_SOUTH:
    update_gamepad_state(state, gamepad, PW_BUTTON_O, event->down);
    break;
  case SDL_GAMEPAD_BUTTON_EAST:
    update_gamepad_state(state, gamepad, PW_BUTTON_X, event->down);
    break;
  case SDL_GAMEPAD_BUTTON_WEST:
    update_gamepad_state(state, gamepad, PW_BUTTON_X, event->down);
    break;
  case SDL_GAMEPAD_BUTTON_NORTH:
    update_gamepad_state(state, gamepad, PW_BUTTON_O, event->down);
    break;
  case SDL_GAMEPAD_BUTTON_BACK:
    update_gamepad_state(state, gamepad, PW_BUTTON_MENU, event->down);
    break;
  case SDL_GAMEPAD_BUTTON_START:
    update_gamepad_state(state, gamepad, PW_BUTTON_MENU, event->down);
    break;
  case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
    update_gamepad_state(state, gamepad, PW_BUTTON_O, event->down);
    break;
  case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
    update_gamepad_state(state, gamepad, PW_BUTTON_X, event->down);
    break;
  case SDL_GAMEPAD_BUTTON_DPAD_UP:
    update_gamepad_state(state, gamepad, PW_BUTTON_UP, event->down);
    break;
  case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
    update_gamepad_state(state, gamepad, PW_BUTTON_DOWN, event->down);
    break;
  case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
    update_gamepad_state(state, gamepad, PW_BUTTON_LEFT, event->down);
    break;
  case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
    update_gamepad_state(state, gamepad, PW_BUTTON_RIGHT, event->down);
    break;
  }

  return SDL_APP_CONTINUE;
}

static SDL_AppResult handle_keyboard(struct pw_appstate *state,
                                     SDL_KeyboardEvent *event) {
  union pw_gamepad_state *gamepad = &state->gamepads[0].state;

  switch (event->key) {
  case SDLK_ESCAPE:
  case SDLK_Q:
    return SDL_APP_SUCCESS;
  case SDLK_Z:
    update_gamepad_state(state, gamepad, PW_BUTTON_O, event->down);
    break;
  case SDLK_X:
    update_gamepad_state(state, gamepad, PW_BUTTON_X, event->down);
    break;
  case SDLK_UP:
  case SDLK_K:
    update_gamepad_state(state, gamepad, PW_BUTTON_UP, event->down);
    break;
  case SDLK_DOWN:
  case SDLK_J:
    update_gamepad_state(state, gamepad, PW_BUTTON_DOWN, event->down);
    break;
  case SDLK_LEFT:
  case SDLK_H:
    update_gamepad_state(state, gamepad, PW_BUTTON_LEFT, event->down);
    break;
  case SDLK_RIGHT:
  case SDLK_L:
    update_gamepad_state(state, gamepad, PW_BUTTON_RIGHT, event->down);
    break;
  case SDLK_RETURN:
    update_gamepad_state(state, gamepad, PW_BUTTON_MENU, event->down);
    break;
  }

  return SDL_APP_CONTINUE;
}

static void blit_framebuffer(struct pw_appstate *state, uint32_t *fb) {
  uint32_t r = (uint32_t)(state->gamepads[0].state.raw << 1);
  uint32_t g = (uint32_t)(state->gamepads[1].state.raw << 9);
  uint32_t px = r | g | 0xffff0000;
  for (int x = 0; x < 128; x++) {
    for (int y = 0; y < 128; y++) {
      fb[x + y * 128] = px;
    }
  }
}

static void render_pxtexture(SDL_Renderer *renderer,
                             struct pw_pxtexture *texture) {
  SDL_RenderTexture(renderer, texture->handle, NULL, &texture->target);
}

static void *wasm_malloc(unsigned int size) { return SDL_malloc((size_t)size); }

static void *wasm_realloc(void *ptr, unsigned int size) {
  return SDL_realloc(ptr, (size_t)size);
}

static void wasm_free(void *ptr) { SDL_free(ptr); }

// TODO(nlordell): FOR TESTING!!!
static void test_wasm_host_mul(wasm_exec_env_t exec, uint64_t *args) {
  (void)exec;
  native_raw_return_type(int32_t, args);
  native_raw_get_arg(int32_t, a, args);
  native_raw_get_arg(int32_t, b, args);
  int32_t r = a * b;
  printf("-- %d * %d = %d\n", a, b, r);
  native_raw_set_return(r);
}

/*
WASM INFO:
  IMPORT:
    env.abort [func (i)->()]
    env.setTempRet0 [func (i)->()]
    env.getTempRet0 [func ()->(i)]
    env.invoke_vii [func (iii)->()]
    env._SDL_ClearError [func ()->()]
    env._SDL_GetError [func ()->(i)]
    env._SDL_GetModState [func ()->(i)]
    env._SDL_GetMouseState [func (ii)->(i)]
    env._SDL_GetTicks [func ()->(i)]
    env._SDL_GetWindowSize [func (iii)->()]
    env._SDL_Init [func (i)->(i)]
    env._SDL_LockAudio [func ()->()]
    env._SDL_LockSurface [func (i)->(i)]
    env._SDL_PollEvent [func (i)->(i)]
    env._SDL_SetVideoMode [func (iiii)->(i)]
    env._SDL_UnlockAudio [func ()->()]
    env._SDL_UnlockSurface [func (i)->()]
    env.___buildEnvironment [func (i)->()]
    env.___lock [func (i)->()]
    env.___setErrNo [func (i)->()]
    env.___syscall140 [func (ii)->(i)]
    env.___syscall145 [func (ii)->(i)]
    env.___syscall146 [func (ii)->(i)]
    env.___syscall195 [func (ii)->(i)]
    env.___syscall220 [func (ii)->(i)]
    env.___syscall221 [func (ii)->(i)]
    env.___syscall5 [func (ii)->(i)]
    env.___syscall54 [func (ii)->(i)]
    env.___syscall6 [func (ii)->(i)]
    env.___unlock [func (i)->()]
    env._abort [func ()->()]
    env._emscripten_asm_const_i [func (i)->(i)]
    env._emscripten_asm_const_ii [func (ii)->(i)]
    env._emscripten_asm_const_iii [func (iii)->(i)]
    env._emscripten_asm_const_iiiii [func (iiiii)->(i)]
    env._emscripten_asm_const_iiiiiii [func (iiiiiii)->(i)]
    env._emscripten_asm_const_iiiiiiiii [func (iiiiiiiii)->(i)]
    env._emscripten_async_wget_data [func (iiii)->()]
    env._emscripten_get_heap_size [func ()->(i)]
    env._emscripten_memcpy_big [func (iii)->(i)]
    env._emscripten_resize_heap [func (i)->(i)]
    env._emscripten_run_script [func (i)->()]
    env._emscripten_set_main_loop [func (iii)->()]
    env._exit [func (i)->()]
    env._gmtime [func (i)->(i)]
    env._localtime [func (i)->(i)]
    env._longjmp [func (ii)->()]
    env._strftime [func (iiii)->(i)]
    env._time [func (i)->(i)]
    env.abortOnCannotGrowMemory [func (i)->(i)]
    env.table [table]
    env.memory [memory]
    env.__table_base [global]
    env.DYNAMICTOP_PTR [global]
    global.NaN [global]
    global.Infinity [global]
  EXPORT:
    ___emscripten_environ_constructor [func ()->()]
    ___errno_location [func ()->(i)]
    __get_daylight [func ()->(i)]
    __get_environ [func ()->(i)]
    __get_timezone [func ()->(i)]
    __get_tzname [func ()->(i)]
    _codo_mixer_callback [func (iii)->()]
    _free [func (i)->()]
    _main [func (ii)->(i)]
    _malloc [func (i)->(i)]
    _memcpy [func (iii)->(i)]
    _memset [func (iii)->(i)]
    _mix_0 [func (ii)->(i)]
    _realloc [func (ii)->(i)]
    _saveSetjmp [func (iiii)->(i)]
    _sbrk [func (i)->(i)]
    _setThrew [func (ii)->()]
    _testSetjmp [func (iii)->(i)]
    dynCall_ii [func (ii)->(i)]
    dynCall_iidiiii [func (iiFiiii)->(i)]
    dynCall_iii [func (iii)->(i)]
    dynCall_iiii [func (iiii)->(i)]
    dynCall_iiiii [func (iiiii)->(i)]
    dynCall_iiiiii [func (iiiiii)->(i)]
    dynCall_jiji [func (iiiii)->(i)]
    dynCall_v [func (i)->()]
    dynCall_vi [func (ii)->()]
    dynCall_vii [func (iii)->()]
    dynCall_viii [func (iiii)->()]
    dynCall_viiiii [func (iiiiii)->()]
    establishStackSpace [func (ii)->()]
    stackAlloc [func (i)->(i)]
    stackRestore [func (i)->()]
    stackSave [func ()->(i)]
*/

static SDL_AppResult scene_cart_selection(struct pw_appstate *state) {
  if (state->cartidx != state->cartidx2) {
    state->cartidx = state->cartidx2;
    if (!load_cart(&state->cartpng, &state->cart,
                   state->carts[state->cartidx])) {
      return FAIL("failed to load cart png");
    }
  }

  SDL_RenderClear(state->renderer);
  if (state->ncarts > 0) {
    render_pxtexture(state->renderer, &state->cartpng);
  } else {
    render_pxtexture(state->renderer, &state->unknown);
  }
  SDL_RenderPresent(state->renderer);

  return SDL_APP_CONTINUE;
}

static SDL_AppResult scene_game_init(struct pw_appstate *state) {
  char err[1024];

  state->instance =
      wasm_runtime_instantiate(state->module, 1024, 0, err, sizeof err);
  if (state->instance == NULL) {
    SDL_SetError("%s", err);
    return FAIL("failed to instantiate PICO-8 WebAssembly module");
  }

  wasm_function_inst_t function =
      wasm_runtime_lookup_function(state->instance, "wamr_test_main");
  if (function == NULL) {
    return FAIL("could not find function");
  }

  wasm_exec_env_t exec = wasm_runtime_create_exec_env(state->instance, 1024);
  if (exec == NULL) {
    return FAIL("failed to create execution environment");
  }

  uint32_t args[] = {0};
  if (!wasm_runtime_call_wasm(exec, function, 1, args)) {
    return FAIL("error calling main");
  }
  printf("=> %d\n", (int32_t)args[0]);

  return SDL_APP_CONTINUE;
}

static SDL_AppResult scene_game(struct pw_appstate *state) {
  void *fb;
  int pitch;
  if (!SDL_LockTexture(state->framebuffer.handle, NULL, &fb, &pitch)) {
    return FAIL("failed to lock framebuffer");
  }
  blit_framebuffer(state, (uint32_t *)fb);
  SDL_UnlockTexture(state->framebuffer.handle);

  SDL_RenderClear(state->renderer);
  render_pxtexture(state->renderer, &state->framebuffer);
  SDL_RenderPresent(state->renderer);

  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppInit(void **appstate, int argc, char **argv) {
  struct pw_appstate *state = SDL_calloc(1, sizeof *state);
  *appstate = state;

  if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
    return FAIL("failed to initialize SDL");
  }

  char *carts = "carts";
  SDL_LogPriority logp = SDL_GetLogPriority(0);

  int c;
  while ((c = getopt(argc, argv, "hb:c:v")) != -1) {
    switch (c) {
    case 'h':
      usage(argv[0]);
      return SDL_APP_SUCCESS;
    case 'c':
      carts = optarg;
      break;
    case 'v':
      logp--;
      if (logp == SDL_LOG_PRIORITY_INVALID) {
        fprintf(stderr, "ERROR: specified -v too many times\n"); // NOLINT
        return SDL_APP_FAILURE;
      }
      break;
    default:
      return SDL_APP_FAILURE;
    }
  }
  SDL_SetLogPriority(0, logp);

  if (!SDL_CreateWindowAndRenderer("PICO-w", 512, 512,
                                   SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                       SDL_WINDOW_RESIZABLE,
                                   &state->window, &state->renderer)) {
    return FAIL("failed to create window");
  }

  if (!SDL_SetWindowMinimumSize(state->window, 160, 205)) {
    return FAIL("failed to configure minimum window size");
  }

  if (!init_pxtexture(state->renderer, &state->framebuffer, 128, 128)) {
    return FAIL("failed to create framebuffer");
  }

  if (!init_pxtexture(state->renderer, &state->unknown, 160, 205)) {
    return FAIL("failed to create unknown cart texture");
  }
  if (!load_unknown_png(&state->unknown)) {
    return FAIL("failed to load unknown cart image");
  }

  if (!init_pxtexture(state->renderer, &state->cartpng, 160, 205)) {
    return FAIL("failed to create cart selection texture");
  }

  char **cartfiles = SDL_GlobDirectory(
      carts, "*.p8.png", SDL_GLOB_CASEINSENSITIVE, &state->ncarts);
  if (cartfiles != NULL) {
    // Unfortunately, SDL returns files without the leading path, so we need to
    // manually pre-pend it to each found cart.
    state->carts = SDL_calloc(state->ncarts, sizeof *state->carts);
    for (int i = 0; i < state->ncarts; i++) {
      SDL_strlcat(state->carts[i], carts, sizeof *state->carts);
      SDL_strlcat(state->carts[i], "/", sizeof *state->carts);
      SDL_strlcat(state->carts[i], cartfiles[i], sizeof *state->carts);
    }
    SDL_free(cartfiles);

    if (!load_cart(&state->cartpng, &state->cart, state->carts[0])) {
      return FAIL("unable to load cart");
    }
  } else {
    SDL_LogWarn(0, "failed to read carts directory. %s", SDL_GetError());
    state->ncarts = 0;
  }

  struct RuntimeInitArgs init = {
      .mem_alloc_type = Alloc_With_Allocator,
      .mem_alloc_option.allocator.malloc_func = &wasm_malloc,
      .mem_alloc_option.allocator.realloc_func = &wasm_realloc,
      .mem_alloc_option.allocator.free_func = &wasm_free,
  };
  if (!wasm_runtime_full_init(&init)) {
    SDL_SetError("unspecified error");
    return FAIL("failed to initialize the WebAssembly runtime");
  }

  struct NativeSymbol env[] = {
      {"host_mul", test_wasm_host_mul, "(ii)i", NULL},
  };
  if (!wasm_runtime_register_natives_raw("foo", env, SDL_arraysize(env))) {
    SDL_SetError("unspecified error");
    return FAIL("failed to register host functions");
  }

  char err[1024];
  state->module =
      //wasm_runtime_load(pico8_wasm.data, pico8_wasm.len, err, sizeof err);
      wasm_runtime_load(test_wasm, sizeof(test_wasm), err, sizeof err);
  if (state->module == NULL) {
    SDL_SetError("%s", err);
    return FAIL("failed to load the PICO-8 WebAssembly module");
  }

  struct NativeGlobal genv[] = {
      {"host_magic_number", {WASM_I32, .of = {.i32 = -964079907}}},
  };
  if (!wasm_runtime_link_globals(state->module, "foo", genv, SDL_arraysize(genv))) {
    SDL_SetError("unspecified error");
    return FAIL("failed to register host globals");
  }

  // TODO(nlordell): remove me
  int32_t count;
  count = wasm_runtime_get_import_count(state->module);
  wasm_import_t import;
  char kind_name[8] = {0};
  char extra_info[128] = {0};
  uint32_t param_count;
  uint32_t j;
  char *cursor;
  wasm_valkind_t valkind;
  for (int32_t i = 0; i < count; i++) {
    wasm_runtime_get_import_type(state->module, i, &import);
    switch (import.kind) {
    case WASM_IMPORT_EXPORT_KIND_FUNC:
      strlcpy(kind_name, "func", sizeof(kind_name));
      cursor = extra_info;
      *(cursor++) = ' ';
      *(cursor++) = '(';
      param_count = wasm_func_type_get_param_count(import.u.func_type);
      for (j = 0; j < param_count; j++) {
        valkind = wasm_func_type_get_param_valkind(import.u.func_type, j);
        switch (valkind) {
        case WASM_I32:
          *(cursor++) = 'i';
          break;
        case WASM_I64:
          *(cursor++) = 'I';
          break;
        case WASM_F32:
          *(cursor++) = 'f';
          break;
        case WASM_F64:
          *(cursor++) = 'F';
          break;
        case WASM_V128:
          *(cursor++) = 'v';
          break;
        case WASM_EXTERNREF:
          *(cursor++) = 'r';
          break;
        case WASM_FUNCREF:
          *(cursor++) = 'R';
          break;
        }
      }
      *(cursor++) = ')';
      *(cursor++) = '-';
      *(cursor++) = '>';
      *(cursor++) = '(';
      param_count = wasm_func_type_get_result_count(import.u.func_type);
      for (j = 0; j < param_count; j++) {
        valkind = wasm_func_type_get_result_valkind(import.u.func_type, j);
        switch (valkind) {
        case WASM_I32:
          *(cursor++) = 'i';
          break;
        case WASM_I64:
          *(cursor++) = 'I';
          break;
        case WASM_F32:
          *(cursor++) = 'f';
          break;
        case WASM_F64:
          *(cursor++) = 'F';
          break;
        case WASM_V128:
          *(cursor++) = 'v';
          break;
        case WASM_EXTERNREF:
          *(cursor++) = 'r';
          break;
        case WASM_FUNCREF:
          *(cursor++) = 'R';
          break;
        }
      }
      *(cursor++) = ')';
      *(cursor++) = 0;
      break;
    case WASM_IMPORT_EXPORT_KIND_TABLE:
      strlcpy(kind_name, "table", sizeof(kind_name));
      extra_info[0] = 0;
      break;
    case WASM_IMPORT_EXPORT_KIND_MEMORY:
      strlcpy(kind_name, "memory", sizeof(kind_name));
      extra_info[0] = 0;
      break;
    case WASM_IMPORT_EXPORT_KIND_GLOBAL:
      strlcpy(kind_name, "global", sizeof(kind_name));
      extra_info[0] = 0;
      break;
    }
    SDL_LogDebug(0, "IMPORT: %s.%s [%s%s]", import.module_name, import.name, kind_name, extra_info);
  }

  count = wasm_runtime_get_export_count(state->module);
  wasm_export_t export;
  for (int32_t i = 0; i < count; i++) {
    wasm_runtime_get_export_type(state->module, i, &export);
    switch (export.kind) {
    case WASM_IMPORT_EXPORT_KIND_FUNC:
      strlcpy(kind_name, "func", sizeof(kind_name));
      cursor = extra_info;
      *(cursor++) = ' ';
      *(cursor++) = '(';
      param_count = wasm_func_type_get_param_count(export.u.func_type);
      for (j = 0; j < param_count; j++) {
        valkind = wasm_func_type_get_param_valkind(export.u.func_type, j);
        switch (valkind) {
        case WASM_I32:
          *(cursor++) = 'i';
          break;
        case WASM_I64:
          *(cursor++) = 'I';
          break;
        case WASM_F32:
          *(cursor++) = 'f';
          break;
        case WASM_F64:
          *(cursor++) = 'F';
          break;
        case WASM_V128:
          *(cursor++) = 'v';
          break;
        case WASM_EXTERNREF:
          *(cursor++) = 'r';
          break;
        case WASM_FUNCREF:
          *(cursor++) = 'R';
          break;
        }
      }
      *(cursor++) = ')';
      *(cursor++) = '-';
      *(cursor++) = '>';
      *(cursor++) = '(';
      param_count = wasm_func_type_get_result_count(export.u.func_type);
      for (j = 0; j < param_count; j++) {
        valkind = wasm_func_type_get_result_valkind(export.u.func_type, j);
        switch (valkind) {
        case WASM_I32:
          *(cursor++) = 'i';
          break;
        case WASM_I64:
          *(cursor++) = 'I';
          break;
        case WASM_F32:
          *(cursor++) = 'f';
          break;
        case WASM_F64:
          *(cursor++) = 'F';
          break;
        case WASM_V128:
          *(cursor++) = 'v';
          break;
        case WASM_EXTERNREF:
          *(cursor++) = 'r';
          break;
        case WASM_FUNCREF:
          *(cursor++) = 'R';
          break;
        }
      }
      *(cursor++) = ')';
      *(cursor++) = 0;
      break;
    case WASM_IMPORT_EXPORT_KIND_TABLE:
      strlcpy(kind_name, "table", sizeof(kind_name));
      extra_info[0] = 0;
      break;
    case WASM_IMPORT_EXPORT_KIND_MEMORY:
      strlcpy(kind_name, "memory", sizeof(kind_name));
      extra_info[0] = 0;
      break;
    case WASM_IMPORT_EXPORT_KIND_GLOBAL:
      strlcpy(kind_name, "global", sizeof(kind_name));
      extra_info[0] = 0;
      break;
    }
    SDL_LogDebug(0, "EXPORT: %s [%s%s]", export.name, kind_name, extra_info);
  }
  // TODO(nlordell): remove me

  state->scene = PW_SCENE_CART_SELECTION;
  state->scene2 = PW_SCENE_CART_SELECTION;
  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void *appstate) {
  struct pw_appstate *state = appstate;

  if (state->scene != state->scene2) {
    state->scene = state->scene2;
    switch (state->scene) {
    case PW_SCENE_CART_SELECTION:
      // TODO(nlordell): re-read cart directory?
      break;
    case PW_SCENE_GAME:
      return scene_game_init(state);
    }
  }

  switch (state->scene) {
  case PW_SCENE_CART_SELECTION:
    return scene_cart_selection(state);
  case PW_SCENE_GAME:
    return scene_game(state);
  }
}

SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *event) {
  struct pw_appstate *state = appstate;

  switch (event->type) {
  case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    return update_target_rect(state, event->window.data1, event->window.data2);
  case SDL_EVENT_QUIT:
    return SDL_APP_SUCCESS;
  case SDL_EVENT_GAMEPAD_ADDED:
    return add_gamepad(state, &event->gdevice);
  case SDL_EVENT_GAMEPAD_REMOVED:
    return remove_gamepad(state, &event->gdevice);
  case SDL_EVENT_GAMEPAD_AXIS_MOTION:
    return handle_axis(state, &event->gaxis);
  case SDL_EVENT_GAMEPAD_BUTTON_UP:
  case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    return handle_button(state, &event->gbutton);
  case SDL_EVENT_KEY_DOWN:
  case SDL_EVENT_KEY_UP:
    return handle_keyboard(state, &event->key);
  }
  return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult result) {
  struct pw_appstate *state = appstate;
  (void)result;

  if (state->module) {
    if (state->instance) {
      wasm_runtime_deinstantiate(state->instance);
    }
    wasm_runtime_unload(state->module);
    wasm_runtime_destroy();
  }
  for (size_t i = 0; i < SDL_arraysize(state->gamepads); i++) {
    SDL_CloseGamepad(state->gamepads[i].handle);
  }
  SDL_DestroyTexture(state->cartpng.handle);
  SDL_DestroyTexture(state->unknown.handle);
  SDL_DestroyTexture(state->framebuffer.handle);
  SDL_DestroyRenderer(state->renderer);
  SDL_DestroyWindow(state->window);
  SDL_free(state->carts);
  SDL_free(state);

  SDL_Log(0, "bye");
}
