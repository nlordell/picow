#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "wasm_export.h"

int main(int argc, char *argv[argc + 1]) {
  FILE *f = fopen("fibonacci.wasm", "w");
  assert(f);

  wasm_runtime_init();

  return EXIT_SUCCESS;
}
