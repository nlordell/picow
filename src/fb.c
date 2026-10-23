#include "fb.h"

struct pw_framebuffer *pw_fb_init(SDL_Renderer *renderer,
                                  enum pw_scale_mode mode) {
  if (!renderer) {
    SDL_InvalidParamError("renderer");
    return NULL;
  }

  SDL_Texture *texture = NULL;
  struct pw_framebuffer *fb = NULL;

  // Web Assembly guarantees little-endian semantics, so the pixel data we get
  // will _always_ be RGBA in **byte** sequence. Use the appropriate single bit
  // count format, which has a stable byte order regardless of our endianness.
  texture =
      SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                        SDL_TEXTUREACCESS_STREAMING, PW_FB_WIDTH, PW_FB_HEIGHT);
  if (!texture) {
    goto error;
  }

  fb = SDL_malloc(sizeof(*fb));
  if (!fb) {
    goto error;
  }

  fb->mode = mode;
  fb->texture = texture;
  SDL_zero(fb->target);
  if (!pw_fb_iterate(fb)) {
    goto error;
  }

  return fb;

error:
  if (texture) {
    SDL_DestroyTexture(texture);
  }
  if (fb) {
    SDL_free(fb);
  }
  return NULL;
}

void pw_fb_free(struct pw_framebuffer *fb) {
  if (!fb) {
    SDL_InvalidParamError("fb");
    return;
  }

  SDL_DestroyTexture(fb->texture);
  SDL_free(fb);
}

bool pw_fb_iterate(struct pw_framebuffer *fb) {
  if (!fb) {
    SDL_InvalidParamError("fb");
    return false;
  }

  return pw_scale(fb->mode, fb->texture, &fb->target);
}

static uint8_t project_component(float r, float start, float size,
                                 uint8_t dim) {
  if (SDL_isnan(r) || SDL_isnan(start) || SDL_isnan(size) ||
      SDL_fabsf(size) < 1.) {
    return 0;
  }

  float dimf = (float)dim;
  float df = SDL_floorf(((r - start) * dimf) / size);
  return (uint8_t)SDL_clamp(df, 0.0, (float)(dim - 1));
}

bool pw_fb_coordinates(struct pw_framebuffer *fb, float wx, float wy,
                       struct pw_coordinates *coords) {
  if (!fb) {
    SDL_InvalidParamError("fb");
    return false;
  }

  SDL_Renderer *renderer = SDL_GetRendererFromTexture(fb->texture);
  if (!renderer) {
    return false;
  }

  float rx, ry;
  if (!SDL_RenderCoordinatesFromWindow(renderer, wx, wy, &rx, &ry)) {
    return false;
  }

  coords->x = project_component(rx, fb->target.x, fb->target.w, PW_FB_WIDTH);
  coords->y = project_component(ry, fb->target.y, fb->target.h, PW_FB_HEIGHT);
  return true;
}

uint8_t *pw_fb_lock(struct pw_framebuffer *fb) {
  if (!fb) {
    SDL_InvalidParamError("fb");
    return NULL;
  }

  void *buffer;
  int pitch;
  if (!SDL_LockTexture(fb->texture, NULL, &buffer, &pitch)) {
    return NULL;
  }

  if (pitch != PW_FB_WIDTH * PW_FB_BYTES_PER_PIXEL) {
    SDL_UnlockTexture(fb->texture);
    SDL_SetError("unexpected framebuffer pitch");
    return NULL;
  }

  return buffer;
}

void pw_fb_unlock(struct pw_framebuffer *fb) {
  if (!fb) {
    SDL_InvalidParamError("fb");
    return;
  }

  SDL_UnlockTexture(fb->texture);
}

bool pw_fb_render(struct pw_framebuffer *fb) {
  if (!fb) {
    SDL_InvalidParamError("fb");
    return false;
  }

  SDL_Renderer *renderer = SDL_GetRendererFromTexture(fb->texture);
  if (!renderer) {
    return false;
  }

  return SDL_RenderTexture(renderer, fb->texture, NULL, &fb->target);
}
