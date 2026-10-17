#ifndef PW_WENV_H
#define PW_WENV_H

#include "cart.h"
#include "fb.h"
#include "input.h"
#include "pico8.h"
#include "wasmrt.h"

/**
 * A host execution context.
 *
 * Contains _borrowed_ references to various components required by the
 * environment host functions.
 */
struct pw_env_ctx {
  struct pw_framebuffer *fb;
  struct pw_input *input;
  struct pw_multicart *carts;
  struct w2c_pico8 *instance;
};

/**
 * The Web Assembly host environment.
 *
 * This holds the required state to implement the host functions imported by
 * the PICO-8 `.wasm` module.
 */
struct w2c_env {
  struct wasm_rt_memory_t memory;
  struct pw_env_ctx context;
  uint32_t main_loop;
};

/**
 * The Web Assembly host globals.
 */
struct w2c_global {
  double infinity;
  double nan;
};

/**
 * Allocates a new host environment with the specified Web Assembly memory size.
 */
struct w2c_env *pw_env_init(size_t memory);

/**
 * Frees the host environement.
 */
void pw_env_free(struct w2c_env *env);

/**
 * Sets a host environment's execution context.
 */
bool pw_env_link(struct w2c_env *env, struct pw_env_ctx context);

#endif
