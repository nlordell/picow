#include <limits.h>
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

static void usage(char const *name) {
  // clang-format off
  printf("Usage: %s [-c <carts>] [-v[v[v]]]\n", name);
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
  char (*carts)[PATH_MAX];
  int ncarts;
  int cartidx;
  int cartidx2;
  wasm_module_t module;
  wasm_module_inst_t instance;
  enum pw_scene scene;
  enum pw_scene scene2;
};

#define FAIL(msg, ...)                                                         \
  (SDL_LogCritical(0, msg ". %s", ##__VA_ARGS__, SDL_GetError()),              \
   SDL_APP_FAILURE)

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

  return FAIL("not yet implemented");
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
  if (cartfiles != NULL && state->ncarts > 0) {
    // Unfortunately, SDL returns files without the leading path, so we need to
    // manually pre-pend it to each found cart.
    state->carts = SDL_calloc(state->ncarts, sizeof *state->carts);
    for (int i = 0; i < state->ncarts; i++) {
      SDL_strlcat(state->carts[i], carts, sizeof *state->carts);
      SDL_strlcat(state->carts[i], "/", sizeof *state->carts);
      size_t clen =
          SDL_strlcat(state->carts[i], cartfiles[i], sizeof *state->carts);
      if (clen + 1 >= PATH_MAX) {
        return FAIL("invalid cart path '%s'", cartfiles[i]);
      }
    }
    SDL_free(cartfiles);

    if (!load_cart(&state->cartpng, &state->cart, state->carts[0])) {
      return FAIL("unable to load cart");
    }
  } else if (cartfiles != NULL) {
    SDL_LogWarn(0, "empty carts directory");
    SDL_free(cartfiles);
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

  struct NativeSymbol env[] = {};
  if (!wasm_runtime_register_natives_raw("env", env, SDL_arraysize(env))) {
    SDL_SetError("unspecified error");
    return FAIL("failed to register host functions");
  }

  char err[1024];
  state->module =
      wasm_runtime_load(pico8_wasm.data, pico8_wasm.len, err, sizeof err);
  if (state->module == NULL) {
    SDL_SetError("%s", err);
    return FAIL("failed to load the PICO-8 WebAssembly module");
  }

  struct NativeGlobal genv[] = {};
  if (!wasm_runtime_link_globals(state->module, "env", genv,
                                 SDL_arraysize(genv)) ||
      !wasm_runtime_link_globals(state->module, "global", genv,
                                 SDL_arraysize(genv))) {
    SDL_SetError("unspecified error");
    return FAIL("failed to register host globals");
  }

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
