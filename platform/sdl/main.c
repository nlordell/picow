#include <SDL3/SDL.h>
#include <unistd.h>

#include "picow.h"

#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL_main.h>

struct appstate {
  size_t ncarts;
  struct pw_cart *carts;
};

static void usage(char const *name) {
  // clang-format off
  printf("Usage: %s [-s <sysroot>] [-v[v[v]]] <cart.rom>[:<name>]...\n", name);
  printf("  -s <sysroot>      The root directory with PICO-8 system files ('pico8.wasm'\n");
  printf("                    and 'pico8.data.pod'). Defaults to 'system'.\n");
  printf("  -v[v[v]]          Increasingly verbose logging.\n");
  printf("  cart.rom[:name]   Cart rom to load, optionally with a cart name. Name will\n");
  printf("                    default to the file's basename with no extension. Can be\n");
  printf("                    specified multiple times for multi-carts, where the first\n");
  printf("                    cart is what is initially loaded.\n");
  // clang-format on
}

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
    uint8_t data[size];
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
      fprintf(stderr, "ERROR: could not load cart '%s'. %s.\n", s,
              SDL_GetError());
      return SDL_APP_FAILURE;
    }
    SDL_LogDebug(0, "loaded cart '%s' as '%s'", s, state->carts->name);
  }

  return SDL_APP_SUCCESS;
}

SDL_AppResult SDL_AppIterate(void *appstate) {
  SDL_LogCritical(0, "not implemented");
  return SDL_APP_FAILURE;
}

SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *event) {
  SDL_LogCritical(0, "not implemented");
  return SDL_APP_FAILURE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult result) {
  struct appstate *state = appstate;

  SDL_free(state->carts);
  SDL_free(state);

  SDL_Log(0, "bye");
}
