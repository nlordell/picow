#ifndef PW_GAME_H
#define PW_GAME_H

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_render.h>

#include <wamr/wamr.h>

#include "cart.h"
#include "fb.h"
#include "input.h"
#include "player.h"
#include "scale.h"

/**
 * Executing PICO-8 game state.
 */
struct pw_game {
  struct pw_framebuffer *fb;
  struct pw_input *input;
  struct pw_multicart *cart;
  wasm_module_t module;
  wasm_module_inst_t instance;
  wasm_exec_env_t exec;
  wasm_function_inst_t malloc;
  wasm_function_inst_t dyncall;
  wasm_function_inst_t mix;
  int32_t mainfn;
  struct {
    bool set;
    uint32_t ptr;
    uint32_t len;
  } error;
};

/**
 * Allocates and initializes the game state.
 */
struct pw_game *pw_game_init(SDL_Renderer *renderer, enum pw_scale_mode mode);

/**
 * Frees the game state.
 */
void pw_game_free(struct pw_game *game);

/**
 * Starts a PICO-8 game.
 */
bool pw_game_start(struct pw_game *game, struct pw_multicart *cart);

/**
 * Handles SDL events for game state.
 */
bool pw_game_event(struct pw_game *game, struct pw_players *players,
                   SDL_Event *event);

/**
 * Iterate a new frame for the game state.
 */
bool pw_game_iterate(struct pw_game *game);

/**
 * Renders the game state.
 */
bool pw_game_render(struct pw_game *game);

#endif
