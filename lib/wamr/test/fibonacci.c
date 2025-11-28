#include <stdint.h>

#define WASM_IMPORT(module, name)                                              \
  __attribute__((import_module(module), import_name(name)))

#define WASM_EXPORT(name)                                                      \
  __attribute__((visibility("default"), export_name(name)))

__asm__(".global maxint\n"
        ".import_module maxint, env\n"
        ".import_name maxint, maxint\n"
        ".globaltype maxint, i32, immutable\n");
static inline int32_t getmaxint() {
  int32_t val;
  __asm__("global.get maxint\n"
          "local.set %w0"
          : "=r"(val));
  return val > 0 ? val : INT32_MAX;
}

WASM_IMPORT("env", "lognumber")
void lognumber(int32_t n);

WASM_EXPORT("fibonacci")
int32_t fibonacci(int32_t i) {
  if (i < 0) {
    return -1;
  }

  uint32_t last = 0;
  uint32_t result = 1;
  for (; i > 0; i--) {
    uint32_t current = result;
    lognumber((int32_t)current);

    result += last;
    last = current;

    if (result > getmaxint()) {
      // overflow
      return -1;
    }
  }

  return (int32_t)result;
}
