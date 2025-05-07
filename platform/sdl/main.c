#include <SDL3/SDL.h>
#include <unistd.h>

#include "picow.h"

#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL_main.h>

struct appstate {
  size_t ncarts;
  struct pw_cart *carts;

  SDL_Window *window;
  SDL_Renderer *renderer;
  SDL_Texture *fb;
  SDL_FRect target;

  SDL_Gamepad *gamepads[8];
};

static void usage(char const *name) {
  // clang-format off
  printf("Usage: %s [-s <sysroot>] [-P] [-v[v[v]]] <cart.rom>[:<name>]...\n", name);
  printf("  -s <sysroot>      The root directory with PICO-8 system files ('pico8.wasm'\n");
  printf("                    and 'pico8.data.pod'). Defaults to 'system'.\n");
  printf("  -v[v[v]]          Increasingly verbose logging.\n");
  printf("  cart.rom[:name]   Cart rom to load, optionally with a cart name. Name will\n");
  printf("                    default to the file's basename minus the '.rom' extension.\n");
  printf("                    Can be specified multiple times for multi-carts, where the\n");
  printf("                    first cart is what is initially loaded.\n");
  // clang-format on
}

#define FAIL(msg)                                                              \
  (SDL_LogCritical(0, msg ". %s", SDL_GetError()), SDL_APP_FAILURE)
#define FAILF(msg, ...)                                                        \
  (SDL_LogCritical(0, msg ". %s", __VA_ARGS__, SDL_GetError()), SDL_APP_FAILURE)

static bool load_cart(struct pw_cart *cart, char *s) {
  bool result = false;

  char *saveptr;
  char *file = SDL_strtok_r(s, ":", &saveptr);
  char *ext = SDL_strrchr(file, '.');
  char *name = SDL_strtok_r(NULL, "", &saveptr);

  SDL_IOStream *rom = SDL_IOFromFile(file, "r");
  if (!rom) {
    goto cleanup;
  }

  if (ext && SDL_strcmp(ext, ".png") == 0) {
    Sint64 size = SDL_GetIOSize(rom);
    if (size < 0) {
      goto cleanup;
    }
    if (size > 1024 * 1024) {
      SDL_SetError("cart .png is too large");
      goto cleanup;
    }
    uint8_t data[1024 * 1024];
    size_t n = SDL_ReadIO(rom, data, (size_t)size);
    if (n != size) {
      goto cleanup;
    }
    struct pw_png png;
    if (!pw_png_decode(&png, data, n)) {
      SDL_SetError("failed to decode cart .png");
      goto cleanup;
    }
    pw_png_load_rom(&png, cart);
  } else {
    size_t n = SDL_ReadIO(rom, cart->rom, sizeof cart->rom);
    if (n != sizeof cart->rom) {
      if (n > 0) {
        SDL_SetError("cart rom is less than 32kB");
      }
      goto cleanup;
    }
    n = SDL_ReadIO(rom, cart->name, 1);
    if (SDL_GetIOStatus(rom) != SDL_IO_STATUS_EOF) {
      if (n > 0) {
        SDL_SetError("cart rom is more than 32kB");
      }
      goto cleanup;
    }
  }

  SDL_memset(cart->name, 0, sizeof cart->name);
  if (name) {
    SDL_strlcpy(cart->name, name, sizeof cart->name);
  } else {
    name = SDL_strrchr(file, '/');
    name = name ? name + 1 : file;
    char *ext = SDL_strrchr(name, '.');
    size_t len = ext ? (size_t)(ext - name + 1) : SDL_strlen(name);
    if (len >= sizeof cart->name) {
      len = sizeof cart->name;
    }
    SDL_strlcpy(cart->name, name, len);
  }

  result = true;

cleanup:
  result &= SDL_CloseIO(rom);
  return result;
}

SDL_AppResult SDL_AppInit(void **appstate, int argc, char *argv[argc + 1]) {
  struct appstate *state = SDL_calloc(1, sizeof *state);
  *appstate = state;

  char *sysroot = "system";
  SDL_LogPriority logp = SDL_GetLogPriority(0);

  int c;
  while ((c = getopt(argc, argv, "hs:v")) != -1) {
    switch (c) {
    case 'h':
      usage(argv[0]);
      return SDL_APP_SUCCESS;
    case 's':
      sysroot = optarg;
      break;
    case 'v':
      logp--;
      if (logp == SDL_LOG_PRIORITY_INVALID) {
        fprintf(stderr, "ERROR: specified -v too many times\n");
        return SDL_APP_FAILURE;
      }
      break;
    default:
      fprintf(stderr, "ERROR: unknown option -%c\n", c);
      return SDL_APP_FAILURE;
    }
  }
  SDL_SetLogPriority(0, logp);

  state->ncarts = argc - optind;
  if (state->ncarts == 0) {
    fprintf(stderr, "ERROR: must specify at least one cart.\n");
    return SDL_APP_FAILURE;
  }

  state->carts = SDL_malloc(sizeof(struct pw_cart[state->ncarts]));
  for (int i = 0; i < state->ncarts; i++) {
    char *s = argv[optind + i];
    if (!load_cart(&state->carts[i], s)) {
      return FAILF("could not load cart '%s'", s);
    }
    SDL_LogDebug(0, "loaded cart '%s' as '%s'", s, state->carts->name);
  }

  if (!SDL_CreateWindowAndRenderer("PICO-w", 512, 512,
                                   SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                       SDL_WINDOW_RESIZABLE,
                                   &state->window, &state->renderer)) {
    return FAIL("failed to create window");
  }

  state->fb = SDL_CreateTexture(state->renderer, SDL_PIXELFORMAT_RGBA32,
                                SDL_TEXTUREACCESS_STREAMING, 128, 128);
  if (state->fb == NULL || !SDL_SetWindowMinimumSize(state->window, 128, 128)) {
    return FAIL("failed to create framebuffer");
  }

  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void *appstate) {
  struct appstate *state = appstate;

  void *pixels;
  int pitch;
  if (!SDL_LockTexture(state->fb, NULL, &pixels, &pitch)) {
    return FAIL("failed to lock framebuffer");
  }
  uint8_t ch = (uint8_t)((SDL_GetTicks() / 10) % 0xff);
  union pw_pixel px = {.ch = {ch, ch, ch, 0xff}};
  for (int x = 0; x < 128; x++) {
    for (int y = 0; y < 128; y++) {
      ((uint32_t *)pixels)[x + y * 128] = px.raw;
    }
  }
  SDL_UnlockTexture(state->fb);

  SDL_RenderClear(state->renderer);
  SDL_RenderTexture(state->renderer, state->fb, NULL, &state->target);
  SDL_RenderPresent(state->renderer);

  return SDL_APP_CONTINUE;
}

static SDL_AppResult update_target_rect(struct appstate *state, int w, int h) {
  float ww = (float)w, wh = (float)h;
  float fbw, fbh;
  if (!SDL_GetTextureSize(state->fb, &fbw, &fbh)) {
    return FAIL("failed to lock framebuffer");
  }

  float scale = SDL_floor(SDL_min(ww / fbw, wh / fbh));
  state->target.w = scale * fbw;
  state->target.h = scale * fbh;

  state->target.x = SDL_floor((ww - state->target.w) / 2.0);
  state->target.y = SDL_floor((wh - state->target.h) / 2.0);

  return SDL_APP_CONTINUE;
}

static SDL_AppResult add_gamepad(struct appstate *state,
                                 SDL_GamepadDeviceEvent *event) {
  size_t ngamepads = SDL_arraysize(state->gamepads);
  size_t i;
  for (i = 0; i < ngamepads; i++) {
    if (state->gamepads[i] == NULL) {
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

  state->gamepads[i] = gamepad;
  return SDL_APP_CONTINUE;
}

static SDL_AppResult remove_gamepad(struct appstate *state,
                                    SDL_GamepadDeviceEvent *event) {
  size_t ngamepads = SDL_arraysize(state->gamepads);
  for (size_t i = 0; i < ngamepads; i++) {
    if (SDL_GetGamepadID(state->gamepads[i]) == event->which) {
      SDL_CloseGamepad(state->gamepads[i]);
      state->gamepads[i] = NULL;
      break;
    }
  }
  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *event) {
  struct appstate *state = appstate;

  switch (event->type) {
  case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    return update_target_rect(state, event->window.data1, event->window.data2);
  case SDL_EVENT_QUIT:
    return SDL_APP_SUCCESS;
  case SDL_EVENT_GAMEPAD_ADDED:
    return add_gamepad(state, &event->gdevice);
  case SDL_EVENT_GAMEPAD_REMOVED:
    return remove_gamepad(state, &event->gdevice);
  case SDL_EVENT_KEY_DOWN:
    switch (event->key.key) {
    case SDLK_ESCAPE:
    case SDLK_Q:
      return SDL_APP_SUCCESS;
    }
  }
  return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult result) {
  struct appstate *state = appstate;

  for (size_t i = 0; i < SDL_arraysize(state->gamepads); i++) {
    SDL_CloseGamepad(state->gamepads[i]);
  }
  SDL_DestroyTexture(state->fb);
  SDL_DestroyRenderer(state->renderer);
  SDL_DestroyWindow(state->window);
  SDL_free(state->carts);
  SDL_free(state);

  SDL_Log(0, "bye");
}
