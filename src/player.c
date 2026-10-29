#include <SDL3/SDL_log.h>

#include "player.h"

struct pw_players *pw_players_init(void) {
  struct pw_players *players = SDL_malloc(sizeof(*players));
  if (!players) {
    return NULL;
  }

  SDL_zerop(players);
  return players;
}

void pw_players_free(struct pw_players *players) {
  if (!players) {
    SDL_InvalidParamError("players");
    return;
  }

  for (size_t i = 0; i < PW_PLAYERS_MAX; ++i) {
    SDL_Gamepad *gamepad = players->gamepads[i];
    if (gamepad) {
      SDL_CloseGamepad(gamepad);
    }
  }
  SDL_free(players);
}

static bool add_gamepad(struct pw_players *players,
                        SDL_GamepadDeviceEvent *event) {
  size_t i;
  for (i = 0; i < PW_PLAYERS_MAX; ++i) {
    if (players->gamepads[i] == NULL) {
      break;
    }
  }

  if (i >= PW_PLAYERS_MAX) {
    SDL_LogDebug(0, "connected gamepad for too many players");
    return true;
  }

  players->gamepads[i] = SDL_OpenGamepad(event->which);
  if (!players->gamepads[i]) {
    SDL_LogWarn(0, "failed to open gamepad: %s", SDL_GetError());
    return true;
  }

  SDL_LogDebug(0, "connected gamepad for player %zu", i + 1);
  return true;
}

static bool remove_gamepad(struct pw_players *players,
                           SDL_GamepadDeviceEvent *event) {
  size_t i = pw_player_find(players, event->which);
  if (i >= PW_PLAYERS_MAX) {
    SDL_LogDebug(0, "disconnected gamepad for unknown player");
    return true;
  }

  SDL_CloseGamepad(players->gamepads[i]);
  players->gamepads[i] = NULL;
  SDL_LogDebug(0, "disconnected gamepad for player %zu", i + 1);
  return true;
}

bool pw_players_event(struct pw_players *players, SDL_Event *event) {
  if (!players) {
    return SDL_InvalidParamError("players");
  }
  if (!event) {
    return SDL_InvalidParamError("event");
  }

  switch (event->type) {
  case SDL_EVENT_GAMEPAD_ADDED:
    return add_gamepad(players, &event->gdevice);
  case SDL_EVENT_GAMEPAD_REMOVED:
    return remove_gamepad(players, &event->gdevice);
  default:
    return true;
  }
}

size_t pw_players_status(struct pw_players *players,
                         bool connected[static PW_PLAYERS_MAX]) {
  if (!players) {
    SDL_InvalidParamError("players");
    SDL_memset(connected, 0, sizeof(bool[PW_PLAYERS_MAX]));
    return 0;
  }

  size_t count = 0;
  for (size_t i = 0; i < PW_PLAYERS_MAX; i++) {
    connected[i] = players->gamepads[i];
    if (connected[i]) {
      ++count;
    }
  }

  return count;
}

size_t pw_player_find(struct pw_players *players, SDL_JoystickID gamepad) {
  for (size_t i = 0; i < PW_PLAYERS_MAX; i++) {
    if (players->gamepads[i] &&
        SDL_GetGamepadID(players->gamepads[i]) == gamepad) {
      return i;
    }
  }
  return PW_PLAYERS_MAX;
}
