#include "bh_assert.h"
#include "platform_api_extension.h"
#include "platform_api_vmcore.h"
#include "platform_internal.h"

#include <execinfo.h>

int bh_platform_init(void) {
  return 0;
}

void bh_platform_destroy(void) {
  return;
}

#define NOT_IMPLEMENTED() \
  do { \
    fprintf(stderr, "'%s' is not implemented\n", __FUNCTION__); \
    void *callstack[128]; \
    int frames = backtrace(callstack, 128); \
    char **strs = backtrace_symbols(callstack, frames); \
    for (int i = 0; i < frames; ++i) { \
      fprintf(stderr, "  %s\n", strs[i]); \
    } \
    free(strs); \
    abort(); \
  } while (0)

void *os_malloc(unsigned int size) {
  NOT_IMPLEMENTED();
}

void *os_realloc(void *ptr, unsigned int size) {
  NOT_IMPLEMENTED();
}

void os_free(void *ptr) {
  NOT_IMPLEMENTED();
}

int os_printf(const char *format, ...) {
  int ret;
  va_list ap;

  va_start(ap, format);
  ret = os_vprintf(format, ap);
  va_end(ap);

  return ret;
}

int os_vprintf(const char *format, va_list ap) {
  return vprintf(format, ap);
}

uint64_t os_time_get_boot_us(void) {
  return 0;
  // TODO: NOT_IMPLEMENTED();
}

korp_tid os_self_thread(void) {
  return 0;
  // TODO: NOT_IMPLEMENTED();
}

uint8_t *os_thread_get_stack_boundary(void) {
  return NULL;
  // TODO: NOT_IMPLEMENTED();
}

int os_mutex_init(korp_mutex *mutex) {
  return 0;
  // TODO: NOT_IMPLEMENTED();
}

int os_mutex_destroy(korp_mutex *mutex) {
  return 0;
  // TODO: NOT_IMPLEMENTED();
}

int os_mutex_lock(korp_mutex *mutex) {
  return 0;
  // TODO: NOT_IMPLEMENTED();
}

int os_mutex_unlock(korp_mutex *mutex) {
  return 0;
  // TODO: NOT_IMPLEMENTED();
}

void *os_mmap(void *hint, size_t size, int prot, int flags, os_file_handle file) {
  if (prot != 0 || flags != 0 || file != os_get_invalid_handle()) {
    NOT_IMPLEMENTED();
  }

  if ((uint64_t)size > UINT32_MAX) {
    return NULL;
  }

  void *buf = wasm_runtime_malloc((unsigned int)size);
  if (buf) {
    memset(buf, 0, size);
  }
  return buf;
}

void os_munmap(void *addr, size_t size) {
  NOT_IMPLEMENTED();
}

int os_mprotect(void *addr, size_t size, int prot) {
  if (prot != (MMAP_PROT_READ | MMAP_PROT_WRITE)) {
    NOT_IMPLEMENTED();
  }
  return 0;
}

void *os_mremap(void *old_addr, size_t old_size, size_t new_size) {
  NOT_IMPLEMENTED();
}

int os_cond_init(korp_cond *cond) {
  NOT_IMPLEMENTED();
}

int os_cond_destroy(korp_cond *cond) {
  NOT_IMPLEMENTED();
}

int os_dumps_proc_mem_info(char *out, unsigned int size) {
  NOT_IMPLEMENTED();
}

os_file_handle os_get_invalid_handle(void) {
  return -1;
  // TODO: NOT_IMPLEMENTED();
}

uint32_t os_getpagesize(void) {
  return 4096;
  // TODO: NOT_IMPLEMENTED();
}

void invokeNative(void (*native_code)(), uint32_t argv[], uint32_t argc) {
  NOT_IMPLEMENTED();
}
