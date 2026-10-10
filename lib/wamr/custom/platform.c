#include "../core/config.h"

#if BH_DEBUG != 0
#define _POSIX_C_SOURCE 200809L
#include <execinfo.h>
#include <time.h>
#endif

#include "bh_assert.h"
#include "platform_api_extension.h"
#include "platform_api_vmcore.h"
#include "platform_internal.h"

#if BH_DEBUG != 0
#define NOT_IMPLEMENTED()                                                      \
  do {                                                                         \
    fprintf(stderr, "'%s' is not implemented\n", __FUNCTION__);                \
    void *callstack[128];                                                      \
    int frames = backtrace(callstack, 128);                                    \
    char **strs = backtrace_symbols(callstack, frames);                        \
    for (int i = 0; i < frames; ++i) {                                         \
      fprintf(stderr, "  %s\n", strs[i]);                                      \
    }                                                                          \
    free(strs);                                                                \
    abort();                                                                   \
  } while (0)
#else
#define NOT_IMPLEMENTED() abort()
#endif

int bh_platform_init(void) { return 0; }
void bh_platform_destroy(void) { return; }
void *os_malloc(unsigned int size) { NOT_IMPLEMENTED(); }
void *os_realloc(void *ptr, unsigned int size) { NOT_IMPLEMENTED(); }
void os_free(void *ptr) { NOT_IMPLEMENTED(); }

int os_printf(const char *format, ...) {
  int ret;
  va_list ap;

  va_start(ap, format);
  ret = os_vprintf(format, ap);
  va_end(ap);

  return ret;
}

int os_vprintf(const char *format, va_list ap) {
#if BH_DEBUG != 0
  return vprintf(format, ap);
#else
  return 0;
#endif
}

uint64_t os_time_get_boot_us(void) {
#if BH_DEBUG != 0
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
    return 0;
  }
  return ((uint64)ts.tv_sec) * 1000 * 1000 + ((uint64)ts.tv_nsec) / 1000;
#else
  return 0;
#endif
}

korp_tid os_self_thread(void) { return 0; }
uint8_t *os_thread_get_stack_boundary(void) { return NULL; }
int os_mutex_init(korp_mutex *mutex) { return 0; }
int os_mutex_destroy(korp_mutex *mutex) { return 0; }
int os_mutex_lock(korp_mutex *mutex) { return 0; }
int os_mutex_unlock(korp_mutex *mutex) { return 0; }

void *os_mmap(void *hint, size_t size, int prot, int flags,
              os_file_handle file) {
  bh_assert(file == os_get_invalid_handle());

  if ((uint64_t)size > UINT32_MAX) {
    return NULL;
  }

  void *buf = wasm_runtime_malloc((unsigned int)size);
  if (buf) {
    memset(buf, 0, size);
  }
  return buf;
}

void os_munmap(void *addr, size_t size) { wasm_runtime_free(addr); }
int os_mprotect(void *addr, size_t size, int prot) { return 0; }

void *os_mremap(void *old_addr, size_t old_size, size_t new_size) {
  return os_mremap_slow(old_addr, old_size, new_size);
}

int os_cond_init(korp_cond *cond) { NOT_IMPLEMENTED(); }
int os_cond_destroy(korp_cond *cond) { NOT_IMPLEMENTED(); }
int os_cond_reltimedwait(korp_cond *cond, korp_mutex *mutex, uint64 useconds) {
  NOT_IMPLEMENTED();
}
int os_cond_signal(korp_cond *cond) { NOT_IMPLEMENTED(); }
int os_dumps_proc_mem_info(char *out, unsigned int size) { NOT_IMPLEMENTED(); }
os_file_handle os_get_invalid_handle(void) { return -1; }
uint32_t os_getpagesize(void) { return 4096; }

void invokeNative(void (*f)(), uint32_t argv[], uint32_t argc) {
  NOT_IMPLEMENTED();
}
