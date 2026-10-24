#include <SDL3/SDL_filesystem.h>

#include "cart.h"
#include "path.h"
#include "png.h"
#include "sysroot.h"

static bool cart_file_path(struct pw_cart_file *file, char const *dir,
                           char const *filename, char const *ext) {
  if (!pw_pathjoin(file->path, PW_CART_PATH_MAX, dir, filename, NULL) ||
      !pw_stripext(file->name, PW_CART_NAME_MAX, filename, ext)) {
    SDL_SetError("invalid cart file name %s", filename);
    return false;
  }

  return true;
}

static int cmp_cart_entry(void const *a, void const *b) {
  struct pw_cart_entry const *ea = a;
  struct pw_cart_entry const *eb = b;
  return SDL_strcmp(ea->file.name, eb->file.name);
}

static int cmp_cart_file(void const *a, void const *b) {
  struct pw_cart_file const *fa = a;
  struct pw_cart_file const *fb = b;
  return SDL_strcmp(fa->name, fb->name);
}

struct pw_carts *pw_carts_list(char const *dir) {
  struct pw_carts *carts = NULL;
  char **cartfiles = NULL;

  SDL_PathInfo pinfo;
  if (!SDL_GetPathInfo(dir, &pinfo) || pinfo.type != SDL_PATHTYPE_DIRECTORY) {
    carts = SDL_malloc(sizeof(struct pw_carts));
    if (!carts) {
      goto error;
    }

    // Set an SDL error while returning an empty carts list. This allows a
    // caller to disambiguate between empty and missing directories.
    SDL_SetError("missing carts directory");
    carts->count = 0;
    return carts;
  }

  int icount;
  cartfiles =
      SDL_GlobDirectory(dir, "*.p8.png", SDL_GLOB_CASEINSENSITIVE, &icount);
  if (!cartfiles || icount < 0) {
    goto error;
  }

  size_t count = (size_t)icount;
  if (count > SIZE_MAX / sizeof(struct pw_cart_entry)) {
    goto error;
  }

  carts = SDL_malloc(sizeof(struct pw_carts) +
                     count * sizeof(struct pw_cart_entry));
  if (!carts) {
    goto error;
  }
  carts->count = 0;

  for (size_t i = 0; i < count; i++) {
    struct pw_cart_entry *entry = &carts->entries[i];
    if (!cart_file_path(&entry->file, dir, cartfiles[i], ".png")) {
      goto error;
    }
    entry->multi = NULL;
    entry->nmulti = 0;
  }

  carts->count = count;
  SDL_qsort(carts->entries, carts->count, sizeof(*carts->entries),
            cmp_cart_entry);

  char multidir[PW_CART_PATH_MAX];
  for (size_t i = 0; i < count; i++) {
    struct pw_cart_entry *entry = &carts->entries[i];

    // We are _guaranteed_ that `len < PW_PATH_MAX` by construction, and that
    // it has a `.p8.png` suffix. This allows us to easily add the `.p8.dir`
    // suffix for the multi-cart directory. Skip carts without a multi-dir.
    size_t len = SDL_strlcpy(multidir, entry->file.path, PW_CART_PATH_MAX);
    SDL_memcpy(multidir + len - 3, "dir", 4);
    if (!SDL_GetPathInfo(multidir, &pinfo) ||
        pinfo.type != SDL_PATHTYPE_DIRECTORY) {
      continue;
    }

    SDL_free(cartfiles);
    cartfiles = SDL_GlobDirectory(multidir, "*.p8.rom",
                                  SDL_GLOB_CASEINSENSITIVE, &icount);
    if (!cartfiles || icount < 0) {
      goto error;
    }
    if (!icount) {
      continue;
    }

    entry->nmulti = (size_t)icount;
    entry->multi = SDL_malloc(entry->nmulti * sizeof(struct pw_cart_file));
    if (!entry->multi) {
      goto error;
    }

    for (size_t j = 0; j < entry->nmulti; j++) {
      if (!cart_file_path(&entry->multi[j], multidir, cartfiles[j], ".rom")) {
        goto error;
      }
    }

    SDL_qsort(entry->multi, entry->nmulti, sizeof(*entry->multi),
              cmp_cart_file);
  }

  SDL_free(cartfiles);
  return carts;

error:
  if (carts) {
    pw_carts_free(carts);
  }
  if (cartfiles) {
    SDL_free(cartfiles);
  }
  return NULL;
}

void pw_carts_free(struct pw_carts *carts) {
  if (!carts) {
    SDL_InvalidParamError("carts");
    return;
  }

  for (size_t i = 0; i < carts->count; i++) {
    if (carts->entries[i].multi) {
      SDL_free(carts->entries[i].multi);
    }
  }
  SDL_free(carts);
}

static bool blit_image(pw_png image, SDL_Texture *texture) {
  SDL_Surface *surface = NULL;
  if (!SDL_LockTextureToSurface(texture, NULL, &surface)) {
    return false;
  }

  if (surface->w != PW_CART_PNG_WIDTH || surface->h != PW_CART_PNG_HEIGHT ||
      surface->pitch != PW_CART_PNG_WIDTH * 4 ||
      surface->format != SDL_PIXELFORMAT_RGBA32 ||
      (uintptr_t)surface->pixels % sizeof(uint32_t)) {
    SDL_UnlockTexture(texture);
    SDL_SetError("invalid cart PNG surface");
    return false;
  }

  // Copy over the raw image data to the surface, while clearing the
  // steganographic encoding of the cart data.
  uint32_t *pixels = surface->pixels;
  for (size_t i = 0; i < PW_CART_PNG_WIDTH * PW_CART_PNG_HEIGHT; i++) {
    union pw_png_pixel px;
    pw_png_pixel(image, i, &px);

    px.raw &= 0xfcfcfcfc;
    px.ch.a |= 0x03;
    pixels[i] = px.raw;
  }

  SDL_UnlockTexture(texture);
  return true;
}

struct pw_cart_png *pw_cart_png_init(SDL_Renderer *renderer) {
  struct pw_cart_png *cart = SDL_malloc(sizeof(struct pw_cart_png));
  if (!cart) {
    return NULL;
  }

  cart->texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                    SDL_TEXTUREACCESS_STREAMING,
                                    PW_CART_PNG_WIDTH, PW_CART_PNG_HEIGHT);
  if (!cart->texture) {
    goto error;
  }
  if (!SDL_SetTextureScaleMode(cart->texture, SDL_SCALEMODE_NEAREST)) {
    goto error;
  }

  pw_png image = pw_png_load(pw_sysroot_unknown_p8_png.data,
                             pw_sysroot_unknown_p8_png.size, PW_CART_PNG_WIDTH,
                             PW_CART_PNG_HEIGHT);
  if (!image) {
    goto error;
  }

  bool ok = blit_image(image, cart->texture);
  SDL_free(image);
  if (!ok) {
    goto error;
  }

  SDL_zeroa(cart->rom);
  return cart;

error:
  pw_cart_png_free(cart);
  return NULL;
}

void pw_cart_png_free(struct pw_cart_png *cart) {
  if (!cart) {
    SDL_InvalidParamError("cart");
    return;
  }

  if (cart->texture) {
    SDL_DestroyTexture(cart->texture);
  }
  SDL_free(cart);
}

static bool load_cart_png(char const *path, SDL_Texture *texture,
                          uint8_t rom[PW_CART_ROM_SIZE]) {

  SDL_IOStream *png = SDL_IOFromFile(path, "rb");
  if (!png) {
    return false;
  }

  bool result = false;
  uint8_t *data = NULL;
  pw_png image = NULL;

  int64_t ssize = SDL_GetIOSize(png);
  if (ssize < 0) {
    goto cleanup;
  }
  if (ssize > 1024 * 1024) {
    SDL_SetError("cart PNG is too large");
    goto cleanup;
  }

  size_t size = (size_t)ssize;
  data = SDL_malloc(size);
  if (!data) {
    goto cleanup;
  }

  size_t n = SDL_ReadIO(png, data, size);
  if (n != size) {
    goto cleanup;
  }

  image = pw_png_load(data, size, PW_CART_PNG_WIDTH, PW_CART_PNG_HEIGHT);
  if (!image) {
    goto cleanup;
  }

  if (texture && !blit_image(image, texture)) {
    goto cleanup;
  }

  // Read steganographically encoded cart ROM.
  for (size_t i = 0; i < PW_CART_ROM_SIZE; i++) {
    union pw_png_pixel px;
    pw_png_pixel(image, i, &px);

    px.raw &= 0x03030303;
    rom[i] = (px.ch.a << 6) | (px.ch.r << 4) | (px.ch.g << 2) | px.ch.b;
  }

  result = true;

cleanup:
  if (image) {
    SDL_free(image);
  }
  if (data) {
    SDL_free(data);
  }
  result &= SDL_CloseIO(png);
  return result;
}

bool pw_cart_png_load(struct pw_cart_entry *entry, struct pw_cart_png *cart) {
  if (!entry) {
    SDL_InvalidParamError("entry");
    return false;
  }
  if (!cart) {
    SDL_InvalidParamError("cart");
    return false;
  }

  return load_cart_png(entry->file.path, cart->texture, cart->rom);
}

static bool load_cart_rom(char const *path, uint8_t rom[PW_CART_ROM_SIZE]) {
  SDL_IOStream *stream = SDL_IOFromFile(path, "rb");
  if (!stream) {
    return false;
  }

  bool result = false;

  Sint64 ssize = SDL_GetIOSize(stream);
  if (ssize != PW_CART_ROM_SIZE) {
    if (ssize >= 0) {
      SDL_SetError("cart ROM is incorrect size");
    }
    goto cleanup;
  }

  size_t n = SDL_ReadIO(stream, rom, PW_CART_ROM_SIZE);
  if (n != PW_CART_ROM_SIZE) {
    goto cleanup;
  }

  result = true;

cleanup:
  result &= SDL_CloseIO(stream);
  return result;
}

struct pw_cart_data *pw_cart_data_load(struct pw_cart_entry *entry,
                                       struct pw_cart_png *cart) {
  if (!entry) {
    SDL_InvalidParamError("entry");
    return NULL;
  }

  size_t count = entry->nmulti + 1;
  struct pw_cart_data *cartdat =
      SDL_malloc(sizeof(struct pw_cart_data) + count * sizeof(struct pw_cart));
  if (!cartdat) {
    return NULL;
  }

  SDL_strlcpy(cartdat->carts->name, entry->file.name, PW_CART_NAME_MAX);
  if (cart) {
    SDL_memcpy(cartdat->carts->rom, cart->rom, PW_CART_ROM_SIZE);
  } else if (!load_cart_png(entry->file.path, NULL, cartdat->carts->rom)) {
    goto error;
  }

  for (size_t i = 1; i < count; ++i) {
    struct pw_cart *c = &cartdat->carts[i];
    struct pw_cart_file *f = &entry->multi[i - 1];

    SDL_strlcpy(c->name, f->name, PW_CART_NAME_MAX);
    if (!load_cart_rom(f->path, c->rom)) {
      goto error;
    }
  }

  cartdat->count = count;
  return cartdat;

error:
  pw_cart_data_free(cartdat);
  return NULL;
}

void pw_cart_data_free(struct pw_cart_data *cartdat) {
  if (!cartdat) {
    SDL_InvalidParamError("cartdat");
    return;
  }

  SDL_free(cartdat);
}
