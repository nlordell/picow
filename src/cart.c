#include <SDL3/SDL_filesystem.h>

#include "cart.h"
#include "path.h"
#include "sysroot.h"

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

#ifdef SDL_PLATFORM_WINDOWS
#define PATH_SEP '\\'
#else
#define PATH_SEP '/'
#endif

static bool cart_file_path(struct pw_cart_file *file, char const *dir,
                           char const *filename, char const *ext) {
  if (!pw_pathjoin(file->path, PW_PATH_MAX, dir, filename, NULL) ||
      !pw_stripext(file->name, PW_NAME_MAX, filename, ext)) {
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
    if (!cart_file_path(&entry->file, dir, cartfiles[i], ".p8.png")) {
      goto error;
    }
    entry->multi = NULL;
    entry->nmulti = 0;
  }

  carts->count = count;
  SDL_qsort(carts->entries, carts->count, sizeof(*carts->entries),
            cmp_cart_entry);

  char multidir[PW_PATH_MAX];
  for (size_t i = 0; i < count; i++) {
    struct pw_cart_entry *entry = &carts->entries[i];

    // We are _guaranteed_ that `len < PW_PATH_MAX` by construction, and that
    // it has a `.p8.png` suffix. This allows us to easily add the `.p8.dir`
    // suffix for the multi-cart directory. Skip carts without a multi-dir.
    size_t len = SDL_strlcpy(multidir, entry->file.path, PW_PATH_MAX);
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
      if (!cart_file_path(&entry->multi[j], multidir, cartfiles[j],
                          ".p8.rom")) {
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

union png_pixel {
  uint32_t raw;
  struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
  } ch;
};

static union png_pixel *load_png(uint8_t const *data, size_t sz) {
  int x, y, n;
  int ok = stbi_info_from_memory(data, sz, &x, &y, &n);
  if (!ok || x != PW_PNG_WIDTH || y != PW_PNG_HEIGHT) {
    SDL_SetError("malformed cart PNG header");
    return NULL;
  }

  stbi_uc *image = stbi_load_from_memory(data, sz, &x, &y, &n, 4);
  if (!image) {
    SDL_SetError("malformed cart PNG");
    return NULL;
  }

  // The desired channels are set to 4, making the STB image library ensure
  // that the resulting image has exactly 4 8-bit colour channels per pixel;
  // allowing us to treat the image as 160x205 32-bit pixels.
  return (union png_pixel *)image;
}

static bool blit_image(union png_pixel const *image, SDL_Texture *texture) {
  SDL_Surface *surface = NULL;
  if (!SDL_LockTextureToSurface(texture, NULL, &surface)) {
    return false;
  }

  if (surface->w != PW_PNG_WIDTH || surface->h != PW_PNG_HEIGHT ||
      surface->pitch != PW_PNG_WIDTH * 4 ||
      surface->format != SDL_PIXELFORMAT_RGBA32) {
    SDL_UnlockTexture(texture);
    SDL_SetError("invalid cart PNG texture size or format");
    return false;
  }

  // Copy over the raw image data to the surface, while clearing the
  // steganographic encoding of the cart data.
  uint32_t *pixels = surface->pixels;
  for (size_t i = 0; i < PW_PNG_WIDTH * PW_PNG_HEIGHT; i++) {
    union png_pixel px = image[i];
    px.raw &= 0xfcfcfcfc;
    px.ch.a |= 0x03;
    pixels[i] = px.raw;
  }

  SDL_UnlockTexture(texture);
  return true;
}

struct pw_cart *pw_cart_init(SDL_Renderer *renderer) {
  struct pw_cart *cart = SDL_malloc(sizeof(struct pw_cart));
  if (!cart) {
    return NULL;
  }

  cart->png = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                SDL_TEXTUREACCESS_STREAMING, PW_PNG_WIDTH,
                                PW_PNG_HEIGHT);
  if (!cart->png) {
    goto error;
  }
  if (!SDL_SetTextureScaleMode(cart->png, SDL_SCALEMODE_NEAREST)) {
    goto error;
  }

  union png_pixel *image = load_png(unknown_p8_png.data, unknown_p8_png.size);
  if (!image) {
    goto error;
  }

  bool ok = blit_image(image, cart->png);
  SDL_free(image);
  if (!ok) {
    goto error;
  }

  SDL_zeroa(cart->rom);
  return cart;

error:
  pw_cart_free(cart);
  return NULL;
}

void pw_cart_free(struct pw_cart *cart) {
  if (!cart) {
    SDL_InvalidParamError("cart");
    return;
  }

  if (cart->png) {
    SDL_DestroyTexture(cart->png);
  }
  SDL_free(cart);
}

static bool load_cart_png(char const *path, SDL_Texture *texture,
                          uint8_t rom[PW_ROM_SIZE]) {

  SDL_IOStream *png = SDL_IOFromFile(path, "rb");
  if (!png) {
    return false;
  }

  bool result = false;
  uint8_t *data = NULL;
  union png_pixel *image = NULL;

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

  image = load_png(data, size);
  if (!image) {
    goto cleanup;
  }

  if (texture && !blit_image(image, texture)) {
    goto cleanup;
  }

  // Read steganographically encoded cart ROM.
  for (size_t i = 0; i < PW_ROM_SIZE; i++) {
    union png_pixel px = image[i];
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

bool pw_cart_load(struct pw_cart_entry *entry, struct pw_cart *cart) {
  if (!entry) {
    SDL_InvalidParamError("entry");
    return false;
  }
  if (!cart) {
    SDL_InvalidParamError("cart");
    return false;
  }

  return load_cart_png(entry->file.path, cart->png, cart->rom);
}

static int cmp_cart_name(void const *a, void const *b) {
  char const *name = a;
  struct pw_cart_file const *file = b;
  return SDL_strcmp(name, file->name);
}

struct pw_multicart *pw_multicart_init(struct pw_cart_entry *entry,
                                       struct pw_cart *cart) {
  if (!entry) {
    SDL_InvalidParamError("entry");
    return NULL;
  }

  struct pw_multicart *multi = SDL_malloc(sizeof(*multi));
  if (!multi) {
    return NULL;
  }

  struct pw_cart_entry *dst = &multi->entry;
  if (entry->nmulti) {
    dst->multi = SDL_malloc(entry->nmulti * sizeof(struct pw_cart_file));
    if (!dst->multi) {
      goto error;
    }

    for (size_t i = 0; i < entry->nmulti; ++i) {
      SDL_memcpy(&dst->multi[i], &entry->multi[i], sizeof(struct pw_cart_file));
    }
  } else {
    dst->multi = NULL;
  }
  SDL_memcpy(&dst->file, &entry->file, sizeof(struct pw_cart_file));
  dst->nmulti = entry->nmulti;

  if (cart) {
    SDL_memcpy(multi->rom, cart->rom, PW_ROM_SIZE);
  } else if (!load_cart_png(entry->file.path, NULL, multi->rom)) {
    goto error;
  }

  return multi;

error:
  pw_multicart_free(multi);
  return NULL;
}

void pw_multicart_free(struct pw_multicart *cart) {
  if (!cart) {
    SDL_InvalidParamError("cart");
    return;
  }

  if (cart->entry.multi) {
    SDL_free(cart->entry.multi);
  }
  SDL_free(cart);
}

bool pw_multicart_load(struct pw_multicart *cart, char const *name) {
  if (!cart) {
    SDL_InvalidParamError("cart");
    return false;
  }
  if (!name) {
    SDL_InvalidParamError("name");
    return false;
  }

  // First, we need to sanitize the name. This simplifies making the carts
  // work with exported SPLORE carts (by removing the leading '#') and with
  // carts that are created without manually mapping ROM paths.
  char sanitized_name[PW_NAME_MAX] = {0};
  if (name[0] == '#') {
    size_t n = SDL_strlcpy(sanitized_name, name + 1, PW_NAME_MAX);
    if (n >= PW_NAME_MAX) {
      return false;
    }
  } else {
    size_t n = SDL_strlen(name);
    if (n >= 3 && !SDL_strcmp(name + n - 3, ".p8")) {
      n -= 3;
    } else if (n >= 7 && (!SDL_strcmp(name + n - 7, ".p8.png") ||
                          !SDL_strcmp(name + n - 7, ".p8.rom"))) {
      n -= 7;
    }
    if (n >= PW_NAME_MAX) {
      return false;
    }
    SDL_strlcpy(sanitized_name, name, n + 1);
  }

  // Check if we are loading the main cart. If so, fall back to loading the
  // main cart PNG.
  if (!SDL_strcmp(cart->entry.file.name, sanitized_name)) {
    return load_cart_png(cart->entry.file.path, NULL, cart->rom);
  }

  // Find the multi-cart by name.
  struct pw_cart_file *file =
      SDL_bsearch(sanitized_name, cart->entry.multi, cart->entry.nmulti,
                  sizeof(*cart->entry.multi), cmp_cart_name);
  if (!file) {
    return false;
  }

  SDL_IOStream *rom = SDL_IOFromFile(file->path, "rb");
  if (!rom) {
    return false;
  }

  bool result = false;

  Sint64 ssize = SDL_GetIOSize(rom);
  if (ssize != PW_ROM_SIZE) {
    if (ssize >= 0) {
      SDL_SetError("cart ROM is incorrect size");
    }
    goto cleanup;
  }

  size_t n = SDL_ReadIO(rom, cart->rom, PW_ROM_SIZE);
  if (n != PW_ROM_SIZE) {
    goto cleanup;
  }

  result = true;

cleanup:
  result &= SDL_CloseIO(rom);
  return result;
}
