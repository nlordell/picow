#include <SDL3/SDL_log.h>

#include "game.h"
#include "pico8.h"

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

  game->userdat = pw_fs_init(NULL);
  if (!game->userdat) {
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
  if (game->userdat) {
    pw_fs_free(game->userdat);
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
  if (game->cartdat) {
    pw_cart_data_free(game->cartdat);
  }
  pw_fs_free(game->userdat);
  SDL_free(game);
}

bool pw_game_start(struct pw_game *game, struct pw_players *players,
                   struct pw_cart_data *cartdat) {
  if (!game) {
    return SDL_InvalidParamError("game");
  }
  if (!players) {
    return SDL_InvalidParamError("players");
  }
  if (!cartdat) {
    return SDL_InvalidParamError("cartdat");
  }

  pw_input_reset(game->input, players);

  if (game->cartdat) {
    pw_cart_data_free(game->cartdat);
  }
  game->cartdat = cartdat;

  if (!pw_env_link(game->env, (struct pw_env_ctx){
                                  .fb = game->fb,
                                  .audio = game->audio,
                                  .input = game->input,
                                  .cartdat = game->cartdat,
                                  .userdat = game->userdat,
                                  .instance = &game->instance,
                              })) {
    return false;
  }
  wasm2c_pico8_instantiate(&game->instance, game->env, NULL);

  struct wasm_rt_trap_handler_t handler;
  if (!wasm_rt_trap_register(&handler)) {
    return false;
  }

  if (wasm_rt_trapped(&handler)) {
    return SDL_SetError("PICO-8 startup execution trapped: %s",
                        wasm_rt_trap_str(handler.code));
  }

  w2c_pico8_0x5F_0x5Femscripten_environ_constructor(&game->instance);

  char const progname[] = "./picow";
  uint32_t arg0 = w2c_pico8_stackAlloc(&game->instance, sizeof(progname));
  wasm_rt_memory_store(&game->env->memory, arg0, progname, sizeof(progname));
  uint32_t argv = w2c_pico8_stackAlloc(&game->instance, 2 * sizeof(arg0));
  wasm_rt_memory_store32(&game->env->memory, argv, arg0);
  wasm_rt_memory_store32(&game->env->memory, argv + 4, 0);

  uint32_t status = w2c_pico8_0x5Fmain(&game->instance, 1, argv);

  wasm_rt_trap_unregister();

  if (status) {
    return SDL_SetError("main returned exit code");
  }
  if (!game->env->data.mainloop) {
    return SDL_SetError("cannot continue without main loop set");
  }

  return true;
}

bool pw_game_event(struct pw_game *game, struct pw_players *players,
                   SDL_Event *event) {
  if (!game) {
    return SDL_InvalidParamError("game");
  }

  return pw_input_event(game->input, players, event);
}

bool pw_game_iterate(struct pw_game *game) {
  if (!game) {
    SDL_InvalidParamError("game");
    return false;
  }

  pw_fb_iterate(game->fb);
  pw_input_iterate(game->input, game->fb);

  struct wasm_rt_trap_handler_t handler;
  if (!wasm_rt_trap_register(&handler)) {
    return false;
  }

  if (wasm_rt_trapped(&handler)) {
    // Make sure to reset any leftover invocation frames in case of
    // a trap, as they point to invalid stack addresses.
    game->env->data.frame = NULL;

    // In case we trapped for an `_exit` call, treat it as a shutdown
    // request instead of a trap.
    if (game->env->data.state.shutdown) {
      goto shutdown;
    }
    return SDL_SetError("PICO-8 iteration execution trapped: %s",
                        wasm_rt_trap_str(handler.code));
  }

  w2c_pico8_dynCall_v(&game->instance, game->env->data.mainloop);

  // TODO(nlordell): we need to improve error handling here, right now
  // it just silently swallows errors.
  if (pw_audio_ready(game->audio)) {
    uint32_t len;
    int16_t *data = pw_audio_lock(game->audio, &len);
    if (!data || !len) {
      goto mixdone;
    }

    uint32_t samples = w2c_pico8_0x5Fmix_0(&game->instance, len, len);
    wasm_rt_memory_load16v(&game->env->memory, samples, (uint16_t *)data, len);
    pw_audio_unlock(game->audio);
  }
mixdone:

  wasm_rt_trap_unregister();

  if (game->env->data.state.shutdown) {
    goto shutdown;
  }

  if (!pw_input_set_pointer_lock(game->input,
                                 game->env->data.state.pointerlock)) {
    SDL_LogWarn(0, "failed to lock pointer: %s", SDL_GetError());
    game->env->data.state.pointerlock = pw_input_get_pointer_lock(game->input);
  }

  if (game->env->data.state.fssync) {
    game->env->data.state.fssync = false;
    if (!pw_fs_sync(game->userdat)) {
      SDL_LogWarn(0, "failed to persist user storage: %s", SDL_GetError());
    }
  }

  return true;

shutdown:
  if (!pw_input_set_pointer_lock(game->input, false)) {
    SDL_LogWarn(0, "failed to reset pointer lock: %s", SDL_GetError());
  }

  // TODO(nlordell): cleanly transition back to cart selection menu.
  return false;
}

bool pw_game_render(struct pw_game *game) { return pw_fb_render(game->fb); }
