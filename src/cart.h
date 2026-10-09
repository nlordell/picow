#ifndef PW_CART_H
#define PW_CART_H

#include <SDL3/SDL_render.h>

/** The maximum supported PICO-8 cart path size. */
#define PW_PATH_MAX 960

/** The maximum supported PICO-8 cart name size. */
#define PW_NAME_MAX 64

/** The size of a PICO-8 ROM. */
#define PW_ROM_SIZE 32768

/** The width in pixels of a PICO-8 PNG. */
#define PW_PNG_WIDTH 160

/** The height in pixels of a PICO-8 PNG. */
#define PW_PNG_HEIGHT 205

/**
 * A PICO-8 cart file that can be loaded.
 *
 * Carts are identified by name for for `LOAD()`-ing within PICO-8, this
 * enables multi-cart support.
 */
struct pw_cart_file {
  char name[PW_NAME_MAX];
  char path[PW_PATH_MAX];
};

/**
 * A top-level loadable cart that can be selected from the cart menu.
 *
 * Each cart has a separate multi-cart sub-directory for adding additional
 * carts that can be `LOAD()`-ed at runtime.
 */
struct pw_cart_entry {
  struct pw_cart_file file;
  struct pw_cart_file *multi;
  size_t nmulti;
};

/**
 * The list of carts read from the carts directory.
 */
struct pw_carts {
  size_t count;
  struct pw_cart_entry entries[];
};

/**
 * A loaded PICO-8 cart, both the cart PNG image as well as its ROM.
 */
struct pw_cart {
  SDL_Texture *png;
  uint8_t rom[PW_ROM_SIZE];
};

/**
 * A selected multi-cart group for running in PICO-8.
 */
struct pw_multicart {
  struct pw_cart_entry entry;
  uint8_t rom[PW_ROM_SIZE];
};

/**
 * List all carts in the `dir`. Returns `NULL` on failure.
 */
struct pw_carts *pw_carts_list(char const *dir);

/**
 * Free all memory associated with a carts list.
 */
void pw_carts_free(struct pw_carts *carts);

/**
 * Initializes an empty cart.
 */
struct pw_cart *pw_cart_init(SDL_Renderer *renderer);

/**
 * Frees a cart and all of its resources.
 */
void pw_cart_free(struct pw_cart *cart);

/**
 * Loads the main cart from an entry.
 *
 * This will also decode and load the PNG to the cart `png` texture for use in
 * rendering.
 */
bool pw_cart_load(struct pw_cart_entry *entry, struct pw_cart *cart);

/**
 * Initializes a multi-cart from a cart entry.
 *
 * Optionally specify a loaded cart to copy the initial ROM from.
 */
struct pw_multicart *pw_multicart_init(struct pw_cart_entry *entry,
                                       struct pw_cart *cart);

/**
 * Frees a multi-cart and all of its resources.
 */
void pw_multicart_free(struct pw_multicart *cart);

/**
 * Loads a multi-cart ROM by name.
 *
 * The name is stripped of `#` and `.(p8|p8.png|p8.rom)` extensions.
 */
bool pw_multicart_load(struct pw_multicart *cart, char const *name);

#endif
