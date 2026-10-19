#include <SDL3/SDL_log.h>

#include "input.h"
#include "menu.h"

struct pw_menu *pw_menu_init(SDL_Renderer *renderer, char const *carts,
                             enum pw_scale_mode mode) {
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

  menu->cart = pw_cart_png_init(renderer);
  if (!menu->cart) {
    goto error;
  }

  if (!menu->carts->count) {
    SDL_LogWarn(0, "empty or missing carts directory");
  } else if (!pw_cart_png_load(&menu->carts->entries[0], menu->cart)) {
    goto error;
  }

  switch (mode) {
  case PW_SCALE_MODE_STRETCH:
    // Stretching the cart PNGs in the menu looks silly, so in case PICO-w is
    // running in stretch mode, then use fill mode for the cart selection.
    menu->mode = PW_SCALE_MODE_FILL;
    break;
  default:
    menu->mode = mode;
    break;
  }

  return menu;

error:
  if (menu->carts) {
    pw_carts_free(menu->carts);
  }
  if (menu->cart) {
    pw_cart_png_free(menu->cart);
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
  pw_cart_png_free(menu->cart);
  SDL_free(menu);
}

static size_t saturating_add(size_t a, size_t b) {
  size_t r = a + b;
  if (r < a) {
    return SIZE_MAX;
  }
  return r;
}

static size_t saturating_sub(size_t a, size_t b) {
  size_t r = a - b;
  if (r > a) {
    return 0;
  }
  return r;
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

  size_t next = menu->selection.next;
  switch (event->type) {
  case SDL_EVENT_GAMEPAD_AXIS_MOTION:
    switch (event->gaxis.axis) {
    case SDL_GAMEPAD_AXIS_LEFTX:
      if (event->gaxis.value < -PW_AXIS_THRESHOLD) {
        next = saturating_sub(next, 1);
      } else if (event->gaxis.value > PW_AXIS_THRESHOLD) {
        next = saturating_add(next, 1);
      }
      break;
    case SDL_GAMEPAD_AXIS_LEFTY:
      if (event->gaxis.value < -PW_AXIS_THRESHOLD) {
        next = saturating_sub(next, 10);
      } else if (event->gaxis.value > PW_AXIS_THRESHOLD) {
        next = saturating_add(next, 10);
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
      next = saturating_sub(next, 10);
      break;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
      next = saturating_add(next, 10);
      break;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
      next = saturating_sub(next, 1);
      break;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
      next = saturating_add(next, 1);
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
      next = saturating_sub(next, 10);
      break;
    case SDLK_DOWN:
    case SDLK_J:
      next = saturating_add(next, 10);
      break;
    case SDLK_LEFT:
    case SDLK_H:
      next = saturating_sub(next, 1);
      break;
    case SDLK_RIGHT:
    case SDLK_L:
      next = saturating_add(next, 1);
      break;
    }
    break;
  }
  menu->selection.next = SDL_min(next, menu->carts->count - 1);

  return true;
}

bool pw_menu_iterate(struct pw_menu *menu, struct pw_cart_data **cartdat) {
  if (!menu) {
    SDL_InvalidParamError("menu");
    return false;
  }
  if (!cartdat) {
    SDL_InvalidParamError("cartdat");
    return false;
  }

  if (menu->selection.current != menu->selection.next) {
    if (!pw_cart_png_load(&menu->carts->entries[menu->selection.next],
                          menu->cart)) {
      return false;
    }
    menu->selection.current = menu->selection.next;
  }

  if (menu->selection.selected) {
    *cartdat = pw_cart_data_load(&menu->carts->entries[menu->selection.current],
                                 menu->cart);
    if (!*cartdat) {
      return false;
    }
    menu->selection.selected = false;
    return true;
  }
  *cartdat = NULL;

  return true;
}

bool pw_menu_render(struct pw_menu *menu) {
  SDL_Texture *png = menu->cart->texture;
  SDL_Renderer *renderer = SDL_GetRendererFromTexture(png);
  if (!renderer) {
    return false;
  }

  SDL_FRect target;
  if (!pw_scale(menu->mode, png, &target)) {
    return false;
  }

  return SDL_RenderTexture(renderer, png, NULL, &target);
}
