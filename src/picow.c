#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "cart.h"
#include "config.h"
#include "debug.h"
#include "game.h"
#include "menu.h"
#include "player.h"

static SDL_AppResult failf(char const *fmt, ...) {
  va_list ap;
  char *msg;
  va_start(ap, fmt);
  int n = SDL_vasprintf(&msg, fmt, ap);
  va_end(ap);

  if (n < 0) {
    msg = "unspecified failure";
  }

  char const *err = SDL_GetError();
  if (err && *err) {
    SDL_LogCritical(0, "%s: %s", msg, err);
  } else {
    SDL_LogCritical(0, "%s", msg);
  }

  if (n >= 0) {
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
  struct pw_config *config;
  struct pw_debug *debug;
  struct pw_players *players;
  struct pw_menu *menu;
  struct pw_game *game;
  enum pw_scene scene;
};

SDL_AppResult SDL_AppInit(void **appstate, int argc, char **argv) {
  struct pw_appstate *state = SDL_calloc(1, sizeof *state);
  if (!state) {
    return SDL_APP_FAILURE;
  }
  *appstate = state;

  if (!SDL_InitSubSystem(SDL_INIT_AUDIO | SDL_INIT_GAMEPAD | SDL_INIT_VIDEO)) {
    return failf("failed to initialize SDL");
  }

  state->config = pw_config_load(argc, argv);
  if (!state->config) {
    char const *err = SDL_GetError();
    if (err && *err) {
      return SDL_APP_FAILURE;
    } else {
      return SDL_APP_SUCCESS;
    }
  }

  SDL_SetLogPriority(0, state->config->logp);
  SDL_LogDebug(0, "using carts directory '%s'", state->config->carts);

  if (!SDL_CreateWindowAndRenderer("PICO-w", 512, 512,
                                   SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                       SDL_WINDOW_RESIZABLE,
                                   &state->window, &state->renderer)) {
    return failf("failed to create window");
  }

  if (!SDL_SetWindowMinimumSize(state->window, PW_CART_PNG_WIDTH,
                                PW_CART_PNG_HEIGHT)) {
    return failf("failed to configure minimum window size");
  }
  if (!SDL_SetRenderVSync(state->renderer, 1)) {
    SDL_LogWarn(0, "failed to enable V-sync: %s", SDL_GetError());
  }

  if (!SDL_HideCursor()) {
    SDL_LogWarn(0, "unable to hide cursor: %s", SDL_GetError());
  }

  if (state->config->debug) {
    state->debug = pw_debug_init(state->renderer);
    if (!state->debug) {
      return failf("failed to initialize debug state");
    }
  }

  state->players = pw_players_init();
  if (!state->players) {
    return failf("failed to initialize player controllers");
  }

  state->menu =
      pw_menu_init(state->renderer, state->config->carts, state->config->mode);
  if (!state->menu) {
    return failf("failed to initialize cart selection state");
  }

  state->game =
      pw_game_init(state->renderer, state->config->mode, state->config->memory);
  if (!state->game) {
    return failf("failed to initialize PICO-8 game state");
  }

  state->scene = PW_SCENE_CART_SELECTION;
  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *event) {
  struct pw_appstate *state = appstate;

  switch (event->type) {
  case SDL_EVENT_QUIT:
    return SDL_APP_SUCCESS;
  case SDL_EVENT_GAMEPAD_ADDED:
  case SDL_EVENT_GAMEPAD_REMOVED:
    if (!pw_players_event(state->players, event)) {
      return failf("failed to player controller connection events");
    }
    /* fallthrough */
  default:
    switch (state->scene) {
    case PW_SCENE_CART_SELECTION:
      if (!pw_menu_event(state->menu, event)) {
        return failf("failed to process cart selection events");
      }
      break;
    case PW_SCENE_GAME:
      if (!pw_game_event(state->game, state->players, event)) {
        return failf("failed to process PICO-8 game events");
      }
      break;
    }
  }

  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void *appstate) {
  struct pw_appstate *state = appstate;

  if (state->debug && !pw_debug_iterate(state->debug)) {
    return SDL_APP_FAILURE;
  }

  if (state->scene == PW_SCENE_CART_SELECTION) {
    struct pw_cart *cart;
    if (!pw_menu_iterate(state->menu, &cart)) {
      return failf("failed to update cart selection menu state");
    }
    if (cart) {
      if (!pw_game_start(state->game, state->players, cart)) {
        return failf("failed to start selected cart");
      }
      state->scene = PW_SCENE_GAME;
    }
  }

  if (state->scene == PW_SCENE_GAME) {
    bool shutdown;
    if (!pw_game_iterate(state->game, &shutdown)) {
      return failf("failed to update PICO-8 game state");
    }

    if (shutdown) {
      state->scene = PW_SCENE_CART_SELECTION;
    }
  }

  bool ok = true;

  ok = ok && SDL_RenderClear(state->renderer);
  switch (state->scene) {
  case PW_SCENE_CART_SELECTION:
    ok = ok && pw_menu_render(state->menu);
    break;
  case PW_SCENE_GAME:
    ok = ok && pw_game_render(state->game);
    break;
  }
  if (state->debug) {
    ok = ok && pw_debug_render(state->debug);
  }
  ok = ok && SDL_RenderPresent(state->renderer);

  if (!ok) {
    return SDL_APP_FAILURE;
  }
  return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult result) {
  struct pw_appstate *state = appstate;
  if (!state) {
    goto bye;
  }

  pw_config_free(state->config);
  if (state->debug) {
    pw_debug_free(state->debug);
  }
  pw_players_free(state->players);
  pw_menu_free(state->menu);
  pw_game_free(state->game);
  SDL_DestroyRenderer(state->renderer);
  SDL_DestroyWindow(state->window);
  SDL_free(state);

bye:
  if (result == SDL_APP_SUCCESS) {
    SDL_LogInfo(0, "bye");
  } else {
    SDL_LogCritical(0, "application error");
  }
}
