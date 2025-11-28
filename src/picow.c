#include "picow.h"

_Static_assert(sizeof(struct pw_gamepad_buttons) == 1,
               "unexpected button state size");

void pw_load_png_cart(struct pw_cart *cart, struct pw_png *png) {
  for (size_t i = 0; i < sizeof cart->rom; i++) {
    size_t x = i % 160;
    size_t y = i / 160;
    union pw_pixel p = png->image[y][x];
    cart->rom[i] = ((p.ch.a & 0b11) << 6) | ((p.ch.r & 0b11) << 4) |
                   ((p.ch.g & 0b11) << 2) | ((p.ch.b & 0b11));
  }
}

bool pw_init(struct pw_state *state) {
  return true;
}
