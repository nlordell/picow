#include "platform_api_extension.h"
#include "platform_api_vmcore.h"
#include "platform_internal.h"

int bh_platform_init(void) {
  return 0;
}

void bh_platform_destroy(void) {
  return;
}

#define NOT_IMPLEMENTED(n) \
  do { \
    fprintf(stderr, "'%s' is not implemented\n", n); \
    abort(); \
  } while (0)

void *os_malloc(unsigned int size) {
  NOT_IMPLEMENTED("os_malloc");
}

void *os_realloc(void *ptr, unsigned int size) {
  NOT_IMPLEMENTED("os_realloc");
}

void os_free(void *ptr) {
  NOT_IMPLEMENTED("os_free");
}

int os_printf(const char *format, ...) {
  NOT_IMPLEMENTED("os_printf");
}

int os_vprintf(const char *format, va_list ap) {
  NOT_IMPLEMENTED("os_vprintf");
}

uint64_t os_time_get_boot_us(void) {
  NOT_IMPLEMENTED("os_time_get_boot_us");
}

korp_tid os_self_thread(void) {
  NOT_IMPLEMENTED("os_self_thread");
}

uint8_t *os_thread_get_stack_boundary(void) {
  NOT_IMPLEMENTED("os_thread_get_stack_boundary");
}

int os_mutex_init(korp_mutex *mutex) {
  return 0;
  // TODO: NOT_IMPLEMENTED("os_mutex_init");
}

int os_mutex_destroy(korp_mutex *mutex) {
  return 0;
  // TODO: NOT_IMPLEMENTED("os_mutex_destroy");
}

int os_mutex_lock(korp_mutex *mutex) {
  return 0;
  // TODO: NOT_IMPLEMENTED("os_mutex_lock");
}

int os_mutex_unlock(korp_mutex *mutex) {
  return 0;
  // TODO: NOT_IMPLEMENTED("os_mutex_unlock");
}

void *os_mmap(void *hint, size_t size, int prot, int flags, os_file_handle file) {
  NOT_IMPLEMENTED("os_mmap");
}

void os_munmap(void *addr, size_t size) {
  NOT_IMPLEMENTED("os_munmap");
}

int os_mprotect(void *addr, size_t size, int prot) {
  NOT_IMPLEMENTED("os_mprotect");
}

void *os_mremap(void *old_addr, size_t old_size, size_t new_size) {
  NOT_IMPLEMENTED("os_mremap");
}

int os_cond_init(korp_cond *cond) {
  NOT_IMPLEMENTED("os_cond_init");
}

int os_cond_destroy(korp_cond *cond) {
  NOT_IMPLEMENTED("os_cond_destroy");
}

int os_dumps_proc_mem_info(char *out, unsigned int size) {
  NOT_IMPLEMENTED("os_dumps_proc_mem_info");
}

os_file_handle os_get_invalid_handle(void) {
  NOT_IMPLEMENTED("os_get_invalid_handle");
}

uint32_t os_getpagesize(void) {
  NOT_IMPLEMENTED("os_getpagesize");
}
