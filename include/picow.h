#ifndef _PICOW_H_
#define _PICOW_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

union pw_pixel {
  uint32_t raw;
  struct pw_pixel_channels {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
  } ch;
};

struct pw_png {
  union pw_pixel image[205][160];
};

bool pw_png_decode(struct pw_png *png, uint8_t const *data, size_t datasize);

struct pw_cart {
  char name[32];
  uint8_t rom[32 * 1024];
};

void pw_load_png_cart(struct pw_cart *cart, struct pw_png *png);

union pw_gamepad {
  uint8_t raw;
  struct pw_gamepad_buttons {
    bool left : 1;
    bool right : 1;
    bool up : 1;
    bool down : 1;
    bool o : 1;
    bool x : 1;
    bool menu : 1;
    bool reserved : 1;
  } b;
};

typedef bool (*pw_list_carts_fn)(char **carts, int *len);
typedef bool (*pw_load_cart_fn)(struct pw_cart *cart, char *name);

struct pw_fs {
    pw_list_carts_fn list;
    pw_load_cart_fn load;
};

struct pw_state {
  struct pw_cart boot;
  union pw_gamepad gamepads[8];


  uint8_t wasm_heap[32 * 1024 * 1024];
};

struct pw_console {
    struct pw_state
};

bool pw_init(struct pw_state *state);

#endif
