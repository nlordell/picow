#ifndef PW_PNG_H
#define PW_PNG_H

#include <SDL3/SDL_stdinc.h>

/**
 * A PNG image.
 */
typedef uint8_t *pw_png;

/**
 * A pixel from a loaded PNG image.
 */
union pw_png_pixel {
  uint32_t raw;
  struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
  } ch;
};

/**
 * Loads a PNG with exact dimensions.
 */
pw_png pw_png_load(uint8_t const *data, size_t sz, size_t w, size_t h);

/**
 * Loads a pixel from the PNG image.
 */
void pw_png_pixel(pw_png png, size_t i, union pw_png_pixel *pixel);

#endif
