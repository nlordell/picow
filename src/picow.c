#include <unistd.h>

#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <wamr/wamr.h>

#include "cart.h"
#include "input.h"
#include "path.h"
#include "sysroot.h"

static void usage(char const *name) {
  printf("Usage: %s [-c <carts>] [-v[v[v]]]\n"
         "  -c <carts>    Carts directory. Defaults to 'carts'.\n"
         "  -v[v[v]]      Increasingly verbose logging.\n",
         pw_basename(name));
}

static SDL_AppResult failf(char const *fmt, ...) {
  va_list ap;
  char *msg;
  va_start(ap, fmt);
  int n = SDL_vasprintf(&msg, fmt, ap);
  va_end(ap);

  if (n <= 0) {
    msg = "unspecified failure";
  }

  char const *err = SDL_GetError();
  if (err) {
    SDL_LogCritical(0, "%s: %s", msg, err);
  } else {
    SDL_LogCritical(0, "%s", msg);
  }

  if (n > 0) {
    SDL_free(msg);
  }

  return SDL_APP_FAILURE;
}

enum pw_scene {
  PW_SCENE_CART_SELECTION,
  PW_SCENE_GAME,
};

struct pw_appstate {
  SDL_Window *window;
  SDL_Renderer *renderer;
  SDL_FRect carttarget;
  struct pw_framebuffer *fb;
  // TODO: Hack until the backing buffer lives in WASM memory.
  uint32_t fbbuf[PW_FB_WIDTH * PW_FB_HEIGHT];
  struct pw_players *players;
  struct pw_input *input;
  struct pw_carts *carts;
  struct pw_cart *cart;
  ssize_t cartidx;
  ssize_t cartidx2;
  wasm_module_t module;
  wasm_module_inst_t instance;
  wasm_exec_env_t exec;
  wasm_function_inst_t dyncall;
  wasm_function_inst_t mix;
  int32_t mainfn;
  enum pw_scene scene;
  enum pw_scene scene2;
};

static bool update_pxtexture_target(SDL_Texture *texture, SDL_FRect *target,
                                    int w, int h) {
  float ww = (float)w, wh = (float)h;
  float fbw, fbh;
  if (!SDL_GetTextureSize(texture, &fbw, &fbh)) {
    return false;
  }

  float scale = SDL_floor(SDL_min(ww / fbw, wh / fbh));
  target->w = scale * fbw;
  target->h = scale * fbh;

  target->x = SDL_floor((ww - target->w) / 2.0);
  target->y = SDL_floor((wh - target->h) / 2.0);

  return true;
}

static SDL_AppResult update_target_rect(struct pw_appstate *state, int w,
                                        int h) {
  switch (state->scene) {
  case PW_SCENE_CART_SELECTION:
    if (!update_pxtexture_target(state->cart->png, &state->carttarget, w, h)) {
      return failf("failed to update texture target");
    }
    break;
  default:
    break;
  }

  return SDL_APP_CONTINUE;
}

static void *wasm_malloc(unsigned int size) { return SDL_malloc((size_t)size); }

static void *wasm_realloc(void *ptr, unsigned int size) {
  return SDL_realloc(ptr, (size_t)size);
}

static void wasm_free(void *ptr) { SDL_free(ptr); }

static SDL_AppResult scene_cart_selection_event(struct pw_appstate *state) {
  // TODO(nlordell): This is slightly incorrect, we actually want to keep track
  // of general button states. Fix once we have a proper scene abstraction.

  ssize_t ncarts = (ssize_t)state->carts->count;
  if (ncarts <= 0) {
    return SDL_APP_CONTINUE;
  }

  uint8_t button = pw_input_btn(state->input, 0);
  if (button & PW_BUTTON_LEFT) {
    state->cartidx2 = SDL_max(0, state->cartidx2 - 1);
  }
  if (button & PW_BUTTON_RIGHT) {
    state->cartidx2 = SDL_min(ncarts - 1, state->cartidx2 + 1);
  }
  if (button & PW_BUTTON_UP) {
    state->cartidx2 = SDL_max(0, state->cartidx2 - 10);
  }
  if (button & PW_BUTTON_DOWN) {
    state->cartidx2 = SDL_min(ncarts - 1, state->cartidx2 + 10);
  }
  if (button & (PW_BUTTON_O | PW_BUTTON_X | PW_BUTTON_MENU)) {
    state->scene2 = PW_SCENE_GAME;
  }

  return SDL_APP_CONTINUE;
}

static SDL_AppResult scene_cart_selection(struct pw_appstate *state) {
  if (state->cartidx != state->cartidx2) {
    state->cartidx = state->cartidx2;
    if (!pw_cart_load(&state->carts->entries[state->cartidx], state->cart)) {
      return failf("failed to load cart png");
    }
  }

  SDL_RenderClear(state->renderer);
  SDL_RenderTexture(state->renderer, state->cart->png, NULL,
                    &state->carttarget);
  SDL_RenderPresent(state->renderer);

  return SDL_APP_CONTINUE;
}

static SDL_AppResult scene_game_init(struct pw_appstate *state) {
  char err[1024];

  state->instance =
      wasm_runtime_instantiate(state->module, 1024, 0, err, sizeof err);
  if (!state->instance) {
    SDL_SetError("%s", err);
    return failf("failed to instantiate PICO-8 WebAssembly module");
  }

  wasm_function_inst_t ctor = wasm_runtime_lookup_function(
      state->instance, "___emscripten_environ_constructor");
  wasm_function_inst_t start =
      wasm_runtime_lookup_function(state->instance, "_main");
  wasm_function_inst_t stackalloc =
      wasm_runtime_lookup_function(state->instance, "stackAlloc");
  wasm_function_inst_t dyncall =
      wasm_runtime_lookup_function(state->instance, "dynCall_v");
  wasm_function_inst_t mix =
      wasm_runtime_lookup_function(state->instance, "_mix_0");
  if (!ctor || !start || !stackalloc || !dyncall || !mix) {
    return failf("could not required exports");
  }

  wasm_exec_env_t exec = wasm_runtime_create_exec_env(state->instance, 1024);
  if (exec == NULL) {
    return failf("failed to create execution environment");
  }
  wasm_runtime_set_user_data(exec, state);

  if (!wasm_runtime_call_wasm(exec, ctor, 0, NULL)) {
    return failf("error calling main");
  }

  uint32_t arg0;
  {
    char const value[] = "./pico8";
    uint32_t args[] = {(uint32_t)sizeof(value)};
    if (!wasm_runtime_call_wasm(exec, stackalloc, 1, args)) {
      return failf("error allocating argument 0");
    }

    arg0 = args[0];
    char *target = wasm_runtime_addr_app_to_native(state->instance, arg0);
    if (!target) {
      return failf("invalid argument 0 address");
    }

    SDL_memcpy(target, value, sizeof(value));
  }

  uint32_t argv;
  {
    uint32_t const value[] = {arg0, 0};
    uint32_t args[] = {(uint32_t)sizeof(value)};
    if (!wasm_runtime_call_wasm(exec, stackalloc, 1, args)) {
      return failf("error allocating arguments array");
    }

    argv = args[0];
    char *target = wasm_runtime_addr_app_to_native(state->instance, argv);
    if (!target) {
      return failf("invalid arguments array address");
    }

    SDL_memcpy(target, value, sizeof(value));
  }

  state->mainfn = 0;
  {
    uint32_t args[] = {1, argv};
    if (!wasm_runtime_call_wasm(exec, start, 2, args)) {
      return failf("error calling main");
    }
    if (args[0]) {
      return failf("main returned exit code");
    }
  }
  if (!state->mainfn) {
    return failf("main loop function not set");
  }

  state->exec = exec;
  state->dyncall = dyncall;
  state->mix = mix;
  return SDL_APP_CONTINUE;
}

static SDL_AppResult scene_game(struct pw_appstate *state) {
  pw_fb_iterate(state->fb);
  pw_input_iterate(state->input, state->fb);

  {
    uint32_t args[] = {state->mainfn};
    if (!wasm_runtime_call_wasm(state->exec, state->dyncall, 1, args)) {
      return failf("error calling main loop function");
    }
  }
  {
    uint32_t args[] = {42, 1337};
    if (!wasm_runtime_call_wasm(state->exec, state->mix, 2, args)) {
      return failf("error calling audio mixer");
    }
    if (!args[0]) {
      return failf("audio mixing failed %d %d", args[0], args[1]);
    }
  }
  {
    // TODO: pretend that our WASM is modifying some backing buffer.
    uint32_t r = (uint32_t)pw_input_btn(state->input, 0) << 1;
    uint32_t g = (uint32_t)pw_input_btn(state->input, 1) << 9;
    uint32_t px = r | g | 0xff2f0000;
    for (int x = 0; x < 128; x++) {
      for (int y = 0; y < 128; y++) {
        int i = x + y * 128;
        if (x == state->input->mouse.pos.x && y == state->input->mouse.pos.y) {
          state->fbbuf[i] = 0xff000000;
          if (state->input->mouse.button & PW_MOUSE_BUTTON_LEFT) {
            state->fbbuf[i] |= 0x0000ff;
          }
          if (state->input->mouse.button & PW_MOUSE_BUTTON_MIDDLE) {
            state->fbbuf[i] |= 0x00ff00;
          }
          if (state->input->mouse.button & PW_MOUSE_BUTTON_RIGHT) {
            state->fbbuf[i] |= 0xff0000;
          }
        } else {
          state->fbbuf[i] = px;
        }
      }
    }
  }

  if (!pw_fb_flip(state->fb, state->fbbuf)) {
    return SDL_APP_FAILURE;
  }

  return SDL_APP_CONTINUE;
}

static void emrt_set_main_loop(wasm_exec_env_t exec, uint64_t *args) {
  native_raw_get_arg(int32_t, func, args);
  native_raw_get_arg(int32_t, fps, args);
  native_raw_get_arg(int32_t, simulate_infinite_loop, args);

  struct pw_appstate *state = wasm_runtime_get_user_data(exec);
  SDL_LogDebug(0, "setting main loop function: %d", func);
  state->mainfn = func;

  // Ignore the fps and simulate infinite loop parameters, they are always 0
  // for PICO-8 anyway.
  (void)fps;
  (void)simulate_infinite_loop;
}

SDL_AppResult SDL_AppInit(void **appstate, int argc, char **argv) {
  struct pw_appstate *state = SDL_calloc(1, sizeof *state);
  *appstate = state;

  if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
    return failf("failed to initialize SDL");
  }

  char *carts = "carts";
  SDL_LogPriority logp = SDL_GetLogPriority(0);

  int c;
  while ((c = getopt(argc, argv, "hc:v")) != -1) {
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
    return failf("failed to create window");
  }

  if (!SDL_SetWindowMinimumSize(state->window, 160, 205)) {
    return failf("failed to configure minimum window size");
  }

  state->fb = pw_fb_init(state->renderer);
  if (!state->fb) {
    return failf("failed to create framebuffer");
  }

  state->players = pw_players_init();
  if (!state->players) {
    return failf("failed to initialize player controllers");
  }

  state->input = pw_input_init();
  if (!state->input) {
    return failf("failed to initialize input state");
  }

  state->cart = pw_cart_init(state->renderer);
  if (!state->cart) {
    return failf("failed to initialize cart");
  }

  state->carts = pw_carts_list(carts);
  if (!state->carts) {
    return failf("failed to read carts directory");
  } else if (!state->carts->count) {
    SDL_LogWarn(0, "empty or missing carts directory");
  } else if (!pw_cart_load(&state->carts->entries[0], state->cart)) {
    return failf("failed to load startup cart");
  }

  struct RuntimeInitArgs init = {
      .mem_alloc_type = Alloc_With_Allocator,
      .mem_alloc_option.allocator.malloc_func = &wasm_malloc,
      .mem_alloc_option.allocator.realloc_func = &wasm_realloc,
      .mem_alloc_option.allocator.free_func = &wasm_free,
  };
  if (!wasm_runtime_full_init(&init)) {
    SDL_SetError("unspecified error");
    return failf("failed to initialize the WebAssembly runtime");
  }

  struct NativeSymbol env[] = {
      {"_emscripten_set_main_loop", emrt_set_main_loop, "(iii)", NULL},
  };
  if (!wasm_runtime_register_natives_raw("env", env, SDL_arraysize(env))) {
    SDL_SetError("unspecified error");
    return failf("failed to register host functions");
  }

  char err[1024];
  state->module = wasm_runtime_load(stub_pico8_wasm.data, stub_pico8_wasm.size,
                                    err, sizeof err);
  if (state->module == NULL) {
    SDL_SetError("%s", err);
    return failf("failed to load the PICO-8 WebAssembly module");
  }

  struct NativeGlobal genv[] = {};
  if (!wasm_runtime_link_globals(state->module, "env", genv,
                                 SDL_arraysize(genv)) ||
      !wasm_runtime_link_globals(state->module, "global", genv,
                                 SDL_arraysize(genv))) {
    SDL_SetError("unspecified error");
    return failf("failed to register host globals");
  }

  state->scene = PW_SCENE_CART_SELECTION;
  state->scene2 = PW_SCENE_CART_SELECTION;
  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void *appstate) {
  struct pw_appstate *state = appstate;

  if (state->scene != state->scene2) {
    state->scene = state->scene2;

    int w, h;
    SDL_GetWindowSizeInPixels(state->window, &w, &h);
    update_target_rect(state, w, h);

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

static SDL_AppResult HACK_gamepad_state(struct pw_appstate *state,
                                        enum pw_button button, bool pressed) {
  // TODO(nlordell): Just a hack for now before we implement a keyboard
  // abstraction and split out the scenes.

  enum pw_button *player = &state->input->players[0];
  if (pressed) {
    *player |= button;
  } else {
    *player &= ~button;
  }

  if (state->scene != PW_SCENE_CART_SELECTION) {
    return SDL_APP_CONTINUE;
  }

  return scene_cart_selection_event(state);
}

static SDL_AppResult handle_keyboard(struct pw_appstate *state,
                                     SDL_KeyboardEvent *event) {
  switch (event->key) {
  case SDLK_ESCAPE:
  case SDLK_Q:
    return SDL_APP_SUCCESS;
  case SDLK_Z:
    return HACK_gamepad_state(state, PW_BUTTON_O, event->down);
  case SDLK_X:
    return HACK_gamepad_state(state, PW_BUTTON_X, event->down);
  case SDLK_UP:
  case SDLK_K:
    return HACK_gamepad_state(state, PW_BUTTON_UP, event->down);
  case SDLK_DOWN:
  case SDLK_J:
    return HACK_gamepad_state(state, PW_BUTTON_DOWN, event->down);
  case SDLK_LEFT:
  case SDLK_H:
    return HACK_gamepad_state(state, PW_BUTTON_LEFT, event->down);
  case SDLK_RIGHT:
  case SDLK_L:
    return HACK_gamepad_state(state, PW_BUTTON_RIGHT, event->down);
  case SDLK_RETURN:
    return HACK_gamepad_state(state, PW_BUTTON_MENU, event->down);
  }

  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *event) {
  struct pw_appstate *state = appstate;

  switch (event->type) {
  case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    return update_target_rect(state, event->window.data1, event->window.data2);
  case SDL_EVENT_QUIT:
    return SDL_APP_SUCCESS;
  case SDL_EVENT_GAMEPAD_ADDED:
  case SDL_EVENT_GAMEPAD_REMOVED:
    if (!pw_players_event(state->players, event)) {
      return SDL_APP_FAILURE;
    };
    break;
  case SDL_EVENT_GAMEPAD_AXIS_MOTION:
  case SDL_EVENT_GAMEPAD_BUTTON_UP:
  case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    if (!pw_input_event(state->input, state->players, event)) {
      return SDL_APP_FAILURE;
    };
    if (state->scene == PW_SCENE_CART_SELECTION) {
      return scene_cart_selection_event(state);
    }
    break;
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
  pw_fb_free(state->fb);
  pw_players_free(state->players);
  pw_input_free(state->input);
  pw_carts_free(state->carts);
  pw_cart_free(state->cart);
  SDL_DestroyRenderer(state->renderer);
  SDL_DestroyWindow(state->window);
  SDL_free(state);

  SDL_Log(0, "bye");
}
