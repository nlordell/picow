#ifndef _WAMR_H_
#define _WAMR_H_

#include "./core/iwasm/include/wasm_export.h"

typedef struct NativeGlobal {
  char *symbol;
  wasm_val_t val;
} NativeGlobal;

WASM_RUNTIME_API_EXTERN bool
wasm_runtime_link_globals(const wasm_module_t module, const char *module_name,
                          const NativeGlobal *globals, uint32_t n_globals);

#endif
