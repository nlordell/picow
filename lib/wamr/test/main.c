#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "wasm_export.h"

#define P_CHECK(x, name) \
  if (!(x)) { \
    perror(name); \
    return EXIT_FAILURE; \
  }

#define WAMR_CHECK(x, err) \
  if (!(x)) { \
    fprintf(stderr, "ERROR: %s\n", err); \
    return EXIT_FAILURE; \
  }

int main(int argc, char *argv[argc + 1]) {
  uint8_t wasm[1024];
  size_t wasmsz;
  {
    FILE *f = fopen("fibonacci.wasm", "r");
    P_CHECK(f, "fopen");
    wasmsz = fread(wasm, 1, sizeof wasm, f);
    P_CHECK(wasmsz, "fread");
    P_CHECK(fclose(f) == 0, "fclose");
  }

  char err[1024];
  uint8_t heap[16 * 1024 * 1024];

  struct RuntimeInitArgs init = {0};
  {
    init.mem_alloc_type = Alloc_With_Pool;
    init.mem_alloc_option.pool.heap_buf = heap;
    init.mem_alloc_option.pool.heap_size = sizeof heap;
    init.native_module_name = "fibonacci.wasm";
    init.native_symbols = NULL;
    init.n_native_symbols = 0;
    init.running_mode = Mode_Interp;
  }

  wasm_runtime_full_init(&init);

  wasm_module_t module = wasm_runtime_load(wasm, sizeof wasm, err, sizeof err);
  WAMR_CHECK(module, err);

  wasm_module_inst_t instance =
    wasm_runtime_instantiate(module, 8092, 8092, err, sizeof err);
  WAMR_CHECK(instance, err);

  return EXIT_SUCCESS;
}
