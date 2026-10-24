#include <SDL3/SDL_error.h>

#include "png.h"

#define STBI_ONLY_PNG
#define STBI_MAX_DIMENSIONS 205
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_LINEAR
#define STBI_NO_STDIO
#define STBI_NO_THREAD_LOCALS
#define STBI_MALLOC(sz) SDL_malloc(sz)
#define STBI_REALLOC(p, sz) SDL_realloc(p, sz)
#define STBI_FREE(p) SDL_free(p)
#define STB_IMAGE_IMPLEMENTATION
#if defined(__GNUC__) || defined(__clang__)
static int stbi__addints_valid(int, int) __attribute__((unused));
static int stbi__mul2shorts_valid(int, int) __attribute__((unused));
#endif
#include <stb/stb_image.h>

pw_png pw_png_load(uint8_t const *data, size_t sz, size_t w, size_t h) {
  if (w > STBI_MAX_DIMENSIONS || h > STBI_MAX_DIMENSIONS) {
    SDL_SetError("image dimensions too large");
    return NULL;
  }

  int x, y, n;
  int ok = stbi_info_from_memory(data, sz, &x, &y, &n);
  if (!ok || x != (int)w || y != (int)h) {
    SDL_SetError("unexpected PNG dimensions");
    return NULL;
  }

  stbi_uc *image = stbi_load_from_memory(data, sz, &x, &y, &n, 4);
  if (!image) {
    SDL_SetError("malformed PNG");
    return NULL;
  }

  return image;
}

void pw_png_pixel(pw_png png, size_t i, union pw_png_pixel *pixel) {
  if (!png) {
    SDL_zerop(pixel);
    return;
  }

  // The desired channels are set to 4, making the STB image library ensure
  // that the resulting image has exactly 4 8-bit colour channels per pixel;
  // allowing us to treat the image as x-by-y 32-bit pixels.
  SDL_memcpy(&pixel->raw, png + i * sizeof(pixel->raw), sizeof(pixel->raw));
}
