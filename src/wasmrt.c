#include <stdlib.h>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_log.h>

#include "wasmrt.h"

bool wasm_rt_is_initialized(void) {
  // Our simplified Web Assembly runtime does not require initialization, so
  // just always return `true`.
  return true;
}

static struct wasm_rt_trap_handler_t *wasm_rt_trap_handler = NULL;

void wasm_rt_trap(enum wasm_rt_trap_t code) {
  struct wasm_rt_trap_handler_t *handler = wasm_rt_trap_handler;
  if (!handler) {
    SDL_LogCritical(0, "trapped without registering a handler: %s",
                    wasm_rt_trap_str(code));
    abort();
  }
  wasm_rt_trap_handler = NULL;

  if (!code) {
    SDL_LogWarn(0, "attempted to trap without a code");
    code = WASM_RT_TRAP_UNREACHABLE;
  }

  handler->code = code;
  longjmp(handler->env, code);
}

char const *wasm_rt_trap_str(enum wasm_rt_trap_t code) {
  switch (code) {
  case WASM_RT_TRAP_OOB:
    return "out-of-bounds memory access";
  case WASM_RT_TRAP_INT_OVERFLOW:
    return "arithmetic overflow";
  case WASM_RT_TRAP_DIV_BY_ZERO:
    return "division by zero";
  case WASM_RT_TRAP_INVALID_CONVERSION:
    return "invalid value conversion";
  case WASM_RT_TRAP_UNREACHABLE:
    return "unreachable";
  case WASM_RT_TRAP_CALL_INDIRECT:
    return "invalid indirect call";
  default:
    return "";
  }
}

bool wasm_rt_trap_register(struct wasm_rt_trap_handler_t *handler) {
  if (!handler) {
    return SDL_InvalidParamError("handler");
  }

  if (wasm_rt_trap_handler) {
    return SDL_SetError("Wasm runtime trap handler already set");
  }

  wasm_rt_trap_handler = handler;
  wasm_rt_trap_handler->code = WASM_RT_TRAP_NONE;
  return true;
}

void wasm_rt_trap_unregister(void) {
  if (!wasm_rt_trap_handler) {
    SDL_SetError("Wasm runtime trap handler not set");
  }

  wasm_rt_trap_handler = NULL;
}

static inline bool memory_oob(struct wasm_rt_memory_t const *mem, uint32_t addr,
                              uint32_t len) {
  // While memory address 0 is _technically_ allowed in Wasm, we reject it in
  // our memory bounds checking, as nothing should ask us to write to it.
  uint32_t end = addr + len;
  return len && (!addr || end < addr || end > mem->size);
}

void wasm_rt_memory_check(struct wasm_rt_memory_t const *mem, uint32_t addr,
                          uint32_t len) {
  if (UNLIKELY(memory_oob(mem, addr, len))) {
    wasm_rt_trap(WASM_RT_TRAP_OOB);
  }
}

// For Wasm memory operations - `wasm2c` generates code on big-endian systems
// where the memory is mirrored, this makes it so that storing integers is
// just a `memcpy` without swapping byte order, but it means that we need to
// store and load bytes backwards, and compute offsets from the end of the
// allocated memory segment.

void wasm_rt_memory_load(struct wasm_rt_memory_t const *mem, uint32_t addr,
                         void *dst, uint32_t len) {
  wasm_rt_memory_check(mem, addr, len);
  wasm_rt_memory_load_unchecked(mem, addr, dst, len);
}

void wasm_rt_memory_load_unchecked(struct wasm_rt_memory_t const *mem,
                                   uint32_t addr, void *dst, uint32_t len) {
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
  SDL_memcpy(dst, mem->data + addr, len);
#else
  uint8_t *bytes = dst;
  for (uint32_t i = 0; i < len; i++) {
    bytes[i] = mem->data[mem->size - addr - i - 1];
  }
#endif
}

uint32_t wasm_rt_memory_load32(struct wasm_rt_memory_t const *mem,
                               uint32_t addr) {
  wasm_rt_memory_check(mem, addr, sizeof(uint32_t));
  return wasm_rt_memory_load32_unchecked(mem, addr);
}

uint32_t wasm_rt_memory_load32_unchecked(struct wasm_rt_memory_t const *mem,
                                         uint32_t addr) {
  uint32_t value;
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
  SDL_memcpy(&value, mem->data + addr, sizeof(value));
#else
  SDL_memcpy(&value, mem->data_end - addr - sizeof(value), sizeof(value));
#endif
  return value;
}

bool wasm_rt_memory_load32_checked(struct wasm_rt_memory_t const *mem,
                                   uint32_t addr, uint32_t *value) {
  if (UNLIKELY(memory_oob(mem, addr, sizeof(*value)))) {
    return false;
  }
  *value = wasm_rt_memory_load32_unchecked(mem, addr);
  return true;
}

size_t wasm_rt_memory_loada(struct wasm_rt_memory_t const *mem, uint32_t addr,
                            char *buf, size_t sz) {
  // This is overly pessimistic in case we try to load a string at the
  // end of our memory region, and cause the bounds check to fail for
  // a valid string that ends before the end of the buffer. This does
  // not appear to be an issue for now, and can be implemented more
  // more correctly in case we ever run into issues.
  wasm_rt_memory_check(mem, addr, sz);
  return wasm_rt_memory_loada_unchecked(mem, addr, buf, sz);
}

size_t wasm_rt_memory_loada_unchecked(struct wasm_rt_memory_t const *mem,
                                      uint32_t addr, char *buf, size_t sz) {
  for (size_t i = 0; i < sz; ++i) {
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
    buf[i] = (char)mem->data[addr + i];
#else
    buf[i] = (char)mem->data[mem->size - addr - i - 1];
#endif
    if (!buf[i]) {
      return i;
    }
  }
  if (sz) {
    buf[sz - 1] = '\0';
  }
  return sz;
}

void wasm_rt_memory_load16v(struct wasm_rt_memory_t const *mem, uint32_t addr,
                            uint16_t *values, uint32_t len) {
  wasm_rt_memory_check(mem, addr, sizeof(*values) * len);
  wasm_rt_memory_load16v_unchecked(mem, addr, values, len);
}

void wasm_rt_memory_load16v_unchecked(struct wasm_rt_memory_t const *mem,
                                      uint32_t addr, uint16_t *values,
                                      uint32_t len) {
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
  SDL_memcpy(values, mem->data + addr, sizeof(*values) * len);
#else
  for (uint32_t i = 0; i < len; i++) {
    SDL_memcpy(values + i, mem->data_end - addr - sizeof(*values) * (i + 1),
               sizeof(*values));
  }
#endif
}

void wasm_rt_memory_store(struct wasm_rt_memory_t *mem, uint32_t addr,
                          void const *src, uint32_t len) {
  wasm_rt_memory_check(mem, addr, len);
  wasm_rt_memory_store_unchecked(mem, addr, src, len);
}

void wasm_rt_memory_store_unchecked(struct wasm_rt_memory_t *mem, uint32_t addr,
                                    void const *src, uint32_t len) {
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
  SDL_memcpy(mem->data + addr, src, len);
#else
  uint8_t const *bytes = src;
  for (uint32_t i = 0; i < len; i++) {
    mem->data[mem->size - addr - i - 1] = bytes[i];
  }
#endif
}

void wasm_rt_memory_store8(struct wasm_rt_memory_t *mem, uint32_t addr,
                           uint8_t value) {
  wasm_rt_memory_check(mem, addr, sizeof(uint8_t));
  wasm_rt_memory_store8_unchecked(mem, addr, value);
}

void wasm_rt_memory_store8_unchecked(struct wasm_rt_memory_t *mem,
                                     uint32_t addr, uint8_t value) {
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
  mem->data[addr] = value;
#else
  mem->data[mem->size - addr - sizeof(value)] = value;
#endif
}

void wasm_rt_memory_store16(struct wasm_rt_memory_t *mem, uint32_t addr,
                            uint16_t value) {
  wasm_rt_memory_check(mem, addr, sizeof(uint16_t));
  wasm_rt_memory_store16_unchecked(mem, addr, value);
}

void wasm_rt_memory_store16_unchecked(struct wasm_rt_memory_t *mem,
                                      uint32_t addr, uint16_t value) {
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
  SDL_memcpy(mem->data + addr, &value, sizeof(value));
#else
  SDL_memcpy(mem->data_end - addr - sizeof(value), &value, sizeof(value));
#endif
}

void wasm_rt_memory_store32(struct wasm_rt_memory_t *mem, uint32_t addr,
                            uint32_t value) {
  wasm_rt_memory_check(mem, addr, sizeof(uint32_t));
  wasm_rt_memory_store32_unchecked(mem, addr, value);
}

void wasm_rt_memory_store32_unchecked(struct wasm_rt_memory_t *mem,
                                      uint32_t addr, uint32_t value) {
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
  SDL_memcpy(mem->data + addr, &value, sizeof(value));
#else
  SDL_memcpy(mem->data_end - addr - sizeof(value), &value, sizeof(value));
#endif
}

void wasm_rt_memory_store64(struct wasm_rt_memory_t *mem, uint32_t addr,
                            uint64_t value) {
  wasm_rt_memory_check(mem, addr, sizeof(uint64_t));
  wasm_rt_memory_store64_unchecked(mem, addr, value);
}

void wasm_rt_memory_store64_unchecked(struct wasm_rt_memory_t *mem,
                                      uint32_t addr, uint64_t value) {
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
  SDL_memcpy(mem->data + addr, &value, sizeof(value));
#else
  SDL_memcpy(mem->data_end - addr - sizeof(value), &value, sizeof(value));
#endif
}

void wasm_rt_memory_set(struct wasm_rt_memory_t *mem, uint32_t addr,
                        uint32_t len, uint8_t value) {
  wasm_rt_memory_check(mem, addr, len);
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
  SDL_memset(mem->data + addr, value, len);
#else
  SDL_memset(mem->data_end - addr - len, value, len);
#endif
}

void wasm_rt_memory_copy(struct wasm_rt_memory_t *mem, uint32_t dst,
                         uint32_t src, uint32_t len) {
  wasm_rt_memory_check(mem, dst, len);
  wasm_rt_memory_check(mem, src, len);
#if SDL_BYTEORDER == SDL_LIL_ENDIAN
  SDL_memmove(mem->data + dst, mem->data + src, len);
#else
  SDL_memmove(mem->data_end - dst - len, mem->data_end - src - len, len);
#endif
}
