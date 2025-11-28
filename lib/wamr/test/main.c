#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "wamr/wamr.h"

#define P_CHECK(x, name)                                                       \
  if (!(x)) {                                                                  \
    perror(name);                                                              \
    return EXIT_FAILURE;                                                       \
  }

#define WAMR_CHECK(x, err)                                                     \
  if (!(x)) {                                                                  \
    fprintf(stderr, "ERROR: %s\n", err);                                       \
    return EXIT_FAILURE;                                                       \
  }

#define LEN_OF(x) ((sizeof(x)) / (sizeof(x)[0]))

static void lognumber(wasm_exec_env_t exec, uint64_t *args) {
  native_raw_get_arg(int32_t, n, args);
  printf("-- %d\n", n);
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

  bool ok;
  char err[1024];
  uint8_t heap[16 * 1024 * 1024];

  struct RuntimeInitArgs init = {
      .mem_alloc_type = Alloc_With_Pool,
      .mem_alloc_option.pool.heap_buf = heap,
      .mem_alloc_option.pool.heap_size = sizeof heap,
  };
  wasm_runtime_full_init(&init);

  struct NativeSymbol env[] = {
      {"lognumber", lognumber, "(i)"},
  };
  ok = wasm_runtime_register_natives_raw("env", env, LEN_OF(env));
  WAMR_CHECK(ok, "failed to register natives");

  wasm_module_t module = wasm_runtime_load(wasm, wasmsz, err, sizeof err);
  WAMR_CHECK(module, err);

  struct NativeGlobal genv[] = {
      {"maxint", {WASM_I32, .of = {.i32 = INT32_MAX}}},
  };
  ok = wasm_runtime_link_globals(module, "env", genv, LEN_OF(genv));
  WAMR_CHECK(ok, "failed to link globals");

  wasm_module_inst_t instance =
      wasm_runtime_instantiate(module, 8092, 0, err, sizeof err);
  WAMR_CHECK(instance, err);

  wasm_function_inst_t function =
      wasm_runtime_lookup_function(instance, "fibonacci");
  WAMR_CHECK(function, "could not find function");

  wasm_exec_env_t exec = wasm_runtime_create_exec_env(instance, 1024);
  WAMR_CHECK(exec, "failed to create execution environment");

  int32_t result;
  {
    uint32_t args[] = {10};
    WAMR_CHECK(wasm_runtime_call_wasm(exec, function, LEN_OF(args), args),
               "failed to call 'fibonacci' function");
    result = args[0];
  }
  printf("=> %d\n", result);

  wasm_runtime_destroy_exec_env(exec);
  wasm_runtime_deinstantiate(instance);
  wasm_runtime_unload(module);
  wasm_runtime_destroy();

  return EXIT_SUCCESS;
}
