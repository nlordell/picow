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

  struct wasm_rt_trap_handler_t handler;
  if (!wasm_rt_trap_register(&handler)) {
    return false;
  }

  if (wasm_rt_trapped(&handler)) {
    return SDL_SetError("PICO-8 startup execution trapped: %s",
                        wasm_rt_trap_str(handler.code));
  }

  w2c_pico8_0x5F_0x5Femscripten_environ_constructor(&game->instance);

  char const *args[] = {"./picow", "-run"};
  uint32_t argv = w2c_pico8_stackAlloc(
      &game->instance, (SDL_arraysize(args) + 1) * sizeof(uint32_t));
  wasm_rt_memory_store32(&game->env->memory,
                         argv + SDL_arraysize(args) * sizeof(uint32_t), 0);
  for (size_t i = 0; i < SDL_arraysize(args); ++i) {
    uint32_t sz = (uint32_t)SDL_strlen(args[i]) + 1;
    uint32_t arg = w2c_pico8_stackAlloc(&game->instance, sz);
    wasm_rt_memory_store(&game->env->memory, arg, args[i], sz);
    wasm_rt_memory_store32(&game->env->memory, argv + i * sizeof(arg), arg);
  }

  uint32_t status =
      w2c_pico8_0x5Fmain(&game->instance, SDL_arraysize(args), argv);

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
    if (pw_env_shutdown(game->env)) {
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

  if (pw_env_shutdown(game->env)) {
    goto shutdown;
  }

  if (!pw_input_set_pointer_lock(game->input,
                                 game->env->data.state.pointerlock)) {
    SDL_LogWarn(0, "failed to lock pointer: %s", SDL_GetError());
    game->env->data.state.pointerlock = pw_input_get_pointer_lock(game->input);
  }

  if (game->env->data.state.fssync) {
    game->env->data.state.fssync = false;
    if (!pw_fs_sync(game->cart->storage)) {
      SDL_LogWarn(0, "failed to persist user storage: %s", SDL_GetError());
    }
  }

  return true;

shutdown:
  if (!pw_input_set_pointer_lock(game->input, false)) {
    SDL_LogWarn(0, "failed to reset pointer lock: %s", SDL_GetError());
  }

  SDL_SetError("TODO(nlordell): implement clean shutdown");
  return false;
}

bool pw_game_render(struct pw_game *game) { return pw_fb_render(game->fb); }
