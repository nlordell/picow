#include <SDL3/SDL_log.h>

#include "input.h"
#include "menu.h"

struct pw_menu *pw_menu_init(SDL_Renderer *renderer, char const *carts) {
  if (!renderer) {
    SDL_InvalidParamError("renderer");
    return NULL;
  }
  if (!carts) {
    SDL_InvalidParamError("carts");
    return NULL;
  }

  struct pw_menu *menu = SDL_malloc(sizeof(*menu));
  if (!menu) {
    return NULL;
  }
  SDL_zerop(menu);

  menu->carts = pw_carts_list(carts);
  if (!menu->carts) {
    goto error;
  }

  menu->cart = pw_cart_init(renderer);
  if (!menu->cart) {
    goto error;
  }

  if (!menu->carts->count) {
    SDL_LogWarn(0, "empty or missing carts directory");
  } else if (!pw_cart_load(&menu->carts->entries[0], menu->cart)) {
    goto error;
  }

  return menu;

error:
  if (menu->carts) {
    pw_carts_free(menu->carts);
  }
  if (menu->cart) {
    pw_cart_free(menu->cart);
  }
  SDL_free(menu);
  return NULL;
}

void pw_menu_free(struct pw_menu *menu) {
  if (!menu) {
    SDL_InvalidParamError("menu");
    return;
  }

  pw_carts_free(menu->carts);
  pw_cart_free(menu->cart);
  SDL_free(menu);
}

static size_t saturating_add(size_t a, ssize_t b) {
  // TODO: yuck...
  if (b < 0) {
    size_t c = (size_t)(-b);
    if (a < c) {
      return 0;
    } else {
      return a - c;
    }
  } else {
    size_t c = a + (size_t)(b);
    if (c < a) {
      return SIZE_MAX;
    } else {
      return c;
    }
  }
}

bool pw_menu_event(struct pw_menu *menu, SDL_Event *event) {
  if (!menu) {
    SDL_InvalidParamError("menu");
    return false;
  }
  if (!event) {
    SDL_InvalidParamError("event");
    return false;
  }

  if (!menu->carts->count) {
    return true;
  }

  ssize_t delta = 0;
  switch (event->type) {
  case SDL_EVENT_GAMEPAD_AXIS_MOTION:
    switch (event->gaxis.axis) {
    case SDL_GAMEPAD_AXIS_LEFTX:
      if (event->gaxis.value < -PW_AXIS_THRESHOLD) {
        delta -= 1;
      } else if (event->gaxis.value > PW_AXIS_THRESHOLD) {
        delta += 1;
      }
      break;
    case SDL_GAMEPAD_AXIS_LEFTY:
      if (event->gaxis.value < -PW_AXIS_THRESHOLD) {
        delta -= 10;
      } else if (event->gaxis.value > PW_AXIS_THRESHOLD) {
        delta += 10;
      }
      break;
    }
    break;
  case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    switch (event->gbutton.button) {
    case SDL_GAMEPAD_BUTTON_NORTH:
    case SDL_GAMEPAD_BUTTON_SOUTH:
    case SDL_GAMEPAD_BUTTON_EAST:
    case SDL_GAMEPAD_BUTTON_WEST:
    case SDL_GAMEPAD_BUTTON_START:
    case SDL_GAMEPAD_BUTTON_BACK:
      menu->selection.selected = true;
      break;
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
      delta -= 10;
      break;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
      delta += 10;
      break;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
      delta -= 1;
      break;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
      delta += 1;
      break;
    }
    break;
  case SDL_EVENT_KEY_DOWN:
    switch (event->key.key) {
    case SDLK_Z:
    case SDLK_X:
    case SDLK_RETURN:
      menu->selection.selected = true;
      break;
    case SDLK_UP:
    case SDLK_K:
      delta -= 10;
      break;
    case SDLK_DOWN:
    case SDLK_J:
      delta += 10;
      break;
    case SDLK_LEFT:
    case SDLK_H:
      delta -= 1;
      break;
    case SDLK_RIGHT:
    case SDLK_L:
      delta += 1;
      break;
    }
  }

  menu->selection.next = SDL_min(saturating_add(menu->selection.next, delta),
                                 menu->carts->count - 1);
  return true;
}

static bool center_rect(SDL_Renderer *renderer, SDL_FRect *target) {
  int rw, rh;
  if (!SDL_GetRenderOutputSize(renderer, &rw, &rh)) {
    return false;
  }

  int scale = SDL_min(rw / PW_PNG_WIDTH, rh / PW_PNG_HEIGHT);
  if (!scale) {
    return false;
  }

  int w = scale * PW_PNG_WIDTH;
  int h = scale * PW_PNG_HEIGHT;
  int x = (rw - w) / 2;
  int y = (rh - h) / 2;

  target->w = (float)w;
  target->h = (float)h;
  target->x = (float)x;
  target->y = (float)y;
  return true;
}

bool pw_menu_iterate(struct pw_menu *menu, struct pw_multicart **cart) {
  if (!menu) {
    SDL_InvalidParamError("menu");
    return false;
  }
  if (!cart) {
    SDL_InvalidParamError("cart");
    return false;
  }

  if (menu->selection.current != menu->selection.next) {
    if (!pw_cart_load(&menu->carts->entries[menu->selection.next],
                      menu->cart)) {
      return false;
    }
    menu->selection.current = menu->selection.next;
  }

  if (menu->selection.selected) {
    *cart = pw_multicart_init(&menu->carts->entries[menu->selection.current],
                              menu->cart);
    if (!*cart) {
      return false;
    }
    menu->selection.selected = false;
    return true;
  }
  *cart = NULL;

  SDL_Texture *png = menu->cart->png;
  SDL_Renderer *renderer = SDL_GetRendererFromTexture(png);
  SDL_FRect target;
  if (!renderer || !center_rect(renderer, &target)) {
    return false;
  }

  return SDL_RenderClear(renderer) &&
         SDL_RenderTexture(renderer, png, NULL, &target) &&
         SDL_RenderPresent(renderer);
}
