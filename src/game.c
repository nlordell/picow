#include <SDL3/SDL_log.h>

#include "game.h"

struct pw_game *pw_game_init(SDL_Renderer *renderer, enum pw_scale_mode mode,
                             size_t memory) {
  SDL_Window *window;
  if (!renderer || !(window = SDL_GetRenderWindow(renderer))) {
    SDL_InvalidParamError("renderer");
    return NULL;
  }

  struct pw_game *game = SDL_calloc(1, sizeof(*game));
  if (!game) {
    return NULL;
  }

  game->env = pw_env_init(memory);
  if (!game->env) {
    goto error;
  }

  game->fb = pw_fb_init(renderer, mode);
  if (!game->fb) {
    goto error;
  }

  game->audio = pw_audio_init();
  if (!game->audio) {
    goto error;
  }

  game->input = pw_input_init(window);
  if (!game->input) {
    goto error;
  }

  return game;

error:
  if (game->env) {
    pw_env_free(game->env);
  }
  if (game->fb) {
    pw_fb_free(game->fb);
  }
  if (game->audio) {
    pw_audio_free(game->audio);
  }
  if (game->input) {
    pw_input_free(game->input);
  }

  SDL_free(game);
  return NULL;
}

void pw_game_free(struct pw_game *game) {
  if (!game) {
    SDL_InvalidParamError("game");
    return;
  }

  pw_fb_free(game->fb);
  pw_audio_free(game->audio);
  pw_input_free(game->input);
  pw_env_free(game->env);
  if (game->cart) {
    pw_fs_sync(game->cart->storage);
    pw_cart_free(game->cart);
  }
  SDL_free(game);
}

bool pw_game_start(struct pw_game *game, struct pw_players *players,
                   struct pw_cart *cart) {
  if (!game) {
    return SDL_InvalidParamError("game");
  }
  if (!players) {
    return SDL_InvalidParamError("players");
  }
  if (!cart) {
    return SDL_InvalidParamError("cart");
  }

  pw_input_reset(game->input, players);

  if (game->cart) {
    pw_cart_free(game->cart);
  }
  game->cart = cart;

  if (!pw_env_link(game->env, (struct pw_env_ctx){
                                  .fb = game->fb,
                                  .audio = game->audio,
                                  .input = game->input,
                                  .cart = game->cart,
                                  .instance = &game->instance,
                              })) {
    return false;
  }
  wasm2c_pico8_instantiate(&game->instance, game->env, NULL);

  return pw_env_start(game->env);
}

bool pw_game_event(struct pw_game *game, struct pw_players *players,
                   SDL_Event *event) {
  if (!game) {
    return SDL_InvalidParamError("game");
  }

  return pw_input_event(game->input, players, event);
}

bool pw_game_iterate(struct pw_game *game, bool *shutdown) {
  if (!game) {
    SDL_InvalidParamError("game");
    return false;
  }

  pw_fb_iterate(game->fb);
  pw_input_iterate(game->input, game->fb);
  return pw_env_iterate(game->env, shutdown);
}

bool pw_game_render(struct pw_game *game) { return pw_fb_render(game->fb); }
