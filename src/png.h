#ifndef _PICOW_PNG_H_
#define _PICOW_PNG_H_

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

#endif
