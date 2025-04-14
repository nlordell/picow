#ifndef _PICOW_H_
#define _PICOW_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct pw_cart {
  char name[32];
  uint8_t rom[32 * 1024];
};

union pw_pixel {
  uint32_t raw;
  struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
  } ch;
};

struct pw_png {
  union pw_pixel image[160][205];
};

bool pw_png_decode(struct pw_png *png, uint8_t const *data, size_t datasize);
void pw_png_load_rom(struct pw_png *png, struct pw_cart *cart);

#endif
