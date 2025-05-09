#include <unistd.h>

#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "picow.h"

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

struct appstate {
  struct pw_state picow;

  SDL_Window *window;
  SDL_Renderer *renderer;
  SDL_Texture *framebuffer;
  SDL_FRect target;
  SDL_Gamepad *gamepads[8];
};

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
    pw_load_png_cart(cart, &png);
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

  SDL_LogDebug(0, "loaded cart '%s' as '%s'", s, cart->name);
  result = true;

cleanup:
  result &= SDL_CloseIO(rom);
  return result;
}

static SDL_AppResult update_target_rect(struct appstate *state, int w, int h) {
  float ww = (float)w, wh = (float)h;
  float fbw, fbh;
  if (!SDL_GetTextureSize(state->framebuffer, &fbw, &fbh)) {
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

  SDL_LogDebug(0, "connected gamepad for player %zu", i + 1);
  state->gamepads[i] = gamepad;
  return SDL_APP_CONTINUE;
}

static SDL_AppResult remove_gamepad(struct appstate *state,
                                    SDL_GamepadDeviceEvent *event) {
  size_t ngamepads = SDL_arraysize(state->gamepads);
  for (size_t i = 0; i < ngamepads; i++) {
    if (SDL_GetGamepadID(state->gamepads[i]) == event->which) {
      SDL_CloseGamepad(state->gamepads[i]);
      SDL_LogDebug(0, "disconnected gamepad for player %zu", i + 1);
      state->picow.gamepads[i].raw = 0;
      break;
    }
  }
  return SDL_APP_CONTINUE;
}

static union pw_gamepad *get_gamepad_state(struct appstate *state,
                                           SDL_JoystickID id) {
  size_t ngamepads = SDL_arraysize(state->gamepads);
  for (size_t i = 0; i < ngamepads; i++) {
    if (SDL_GetGamepadID(state->gamepads[i]) == id) {
      return &state->picow.gamepads[i];
    }
  }
  return NULL;
}

static SDL_AppResult handle_axis(struct appstate *state,
                                 SDL_GamepadAxisEvent *event) {
  union pw_gamepad *gamepad = get_gamepad_state(state, event->which);
  if (gamepad == NULL) {
    return SDL_APP_CONTINUE;
  }

#define MAP_AXIS(sdlaxis, minus, plus)                                         \
  case sdlaxis:                                                                \
    gamepad->b.minus = event->value < -10000;                                  \
    gamepad->b.plus = event->value > 10000;                                    \
    break

  switch (event->axis) {
    MAP_AXIS(SDL_GAMEPAD_AXIS_LEFTX, left, right);
    MAP_AXIS(SDL_GAMEPAD_AXIS_LEFTY, up, down);
  }

  // We also update the gamepad for player 2, which receives
  // keypresses from the player 1's device to make playing games like
  // POOM more fun.
  if (gamepad == &state->picow.gamepads[0] && state->gamepads[1] == NULL) {
    gamepad++;
    switch (event->axis) {
      MAP_AXIS(SDL_GAMEPAD_AXIS_RIGHTX, left, right);
      MAP_AXIS(SDL_GAMEPAD_AXIS_RIGHTY, up, down);
      MAP_AXIS(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, reserved, o);
      MAP_AXIS(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, reserved, x);
    }
  }

#undef MAP_AXIS

  return SDL_APP_CONTINUE;
}

static SDL_AppResult handle_button(struct appstate *state,
                                   SDL_GamepadButtonEvent *event) {
  union pw_gamepad *gamepad = get_gamepad_state(state, event->which);
  if (gamepad == NULL) {
    return SDL_APP_CONTINUE;
  }

#define MAP_BUTTON(sdlbtn, gbtn)                                               \
  case sdlbtn:                                                                 \
    gamepad->b.gbtn = event->down;                                             \
    break

  switch (event->button) {
    MAP_BUTTON(SDL_GAMEPAD_BUTTON_SOUTH, o);
    MAP_BUTTON(SDL_GAMEPAD_BUTTON_EAST, x);
    MAP_BUTTON(SDL_GAMEPAD_BUTTON_WEST, x);
    MAP_BUTTON(SDL_GAMEPAD_BUTTON_NORTH, o);
    MAP_BUTTON(SDL_GAMEPAD_BUTTON_BACK, menu);
    MAP_BUTTON(SDL_GAMEPAD_BUTTON_START, menu);
    MAP_BUTTON(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, o);
    MAP_BUTTON(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, x);
    MAP_BUTTON(SDL_GAMEPAD_BUTTON_DPAD_UP, up);
    MAP_BUTTON(SDL_GAMEPAD_BUTTON_DPAD_DOWN, down);
    MAP_BUTTON(SDL_GAMEPAD_BUTTON_DPAD_LEFT, left);
    MAP_BUTTON(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, right);
  }

#undef MAP_BUTTON

  return SDL_APP_CONTINUE;
}

static SDL_AppResult handle_keyboard(struct appstate *state,
                                     SDL_KeyboardEvent *event) {
  return SDL_APP_CONTINUE;
}

static void blit_framebuffer(struct appstate *state, uint32_t *fb) {
  uint8_t r = state->picow.gamepads[0].raw << 1;
  uint8_t g = state->picow.gamepads[1].raw << 2;
  union pw_pixel px = {.ch = {r, g, 0xff, 0xff}};
  for (int x = 0; x < 128; x++) {
    for (int y = 0; y < 128; y++) {
      fb[x + y * 128] = px.raw;
    }
  }
}

SDL_AppResult SDL_AppInit(void **appstate, int argc, char **argv) {
  struct appstate *state = SDL_calloc(1, sizeof *state);
  *appstate = state;

  if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
    return FAIL("failed to initialize SDL");
  }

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

  state->picow.ncarts = argc - optind;
  if (state->picow.ncarts == 0) {
    fprintf(stderr, "ERROR: must specify at least one cart.\n");
    return SDL_APP_FAILURE;
  }

  state->picow.carts = SDL_malloc(sizeof(struct pw_cart[state->picow.ncarts]));
  for (int i = 0; i < state->picow.ncarts; i++) {
    char *s = argv[optind + i];
    if (!load_cart(&state->picow.carts[i], s)) {
      return FAILF("could not load cart '%s'", s);
    }
  }

  if (!SDL_CreateWindowAndRenderer("PICO-w", 512, 512,
                                   SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                       SDL_WINDOW_RESIZABLE,
                                   &state->window, &state->renderer)) {
    return FAIL("failed to create window");
  }

  state->framebuffer =
      SDL_CreateTexture(state->renderer, SDL_PIXELFORMAT_RGBA32,
                        SDL_TEXTUREACCESS_STREAMING, 128, 128);
  if (state->framebuffer == NULL ||
      !SDL_SetWindowMinimumSize(state->window, 128, 128)) {
    return FAIL("failed to create framebuffer");
  }

  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void *appstate) {
  struct appstate *state = appstate;

  void *fb;
  int pitch;
  if (!SDL_LockTexture(state->framebuffer, NULL, &fb, &pitch)) {
    return FAIL("failed to lock framebuffer");
  }
  blit_framebuffer(state, (uint32_t *)fb);
  SDL_UnlockTexture(state->framebuffer);

  SDL_RenderClear(state->renderer);
  SDL_RenderTexture(state->renderer, state->framebuffer, NULL, &state->target);
  SDL_RenderPresent(state->renderer);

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
  case SDL_EVENT_GAMEPAD_AXIS_MOTION:
    return handle_axis(state, &event->gaxis);
  case SDL_EVENT_GAMEPAD_BUTTON_UP:
  case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    return handle_button(state, &event->gbutton);
  case SDL_EVENT_KEY_DOWN:
  case SDL_EVENT_KEY_UP:
    switch (event->key.key) {
    case SDLK_ESCAPE:
    case SDLK_Q:
      return SDL_APP_SUCCESS;
    default:
      return handle_keyboard(state, &event->key);
    }
  }
  return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult result) {
  struct appstate *state = appstate;

  for (size_t i = 0; i < SDL_arraysize(state->gamepads); i++) {
    SDL_CloseGamepad(state->gamepads[i]);
  }
  SDL_DestroyTexture(state->framebuffer);
  SDL_DestroyRenderer(state->renderer);
  SDL_DestroyWindow(state->window);
  SDL_free(state->picow.carts);
  SDL_free(state);

  SDL_Log(0, "bye");
}
