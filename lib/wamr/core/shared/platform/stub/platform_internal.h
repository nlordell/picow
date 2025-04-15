#ifndef _PLATFORM_INTERNAL_H_
#define _PLATFORM_INTERNAL_H_

#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern uint32_t os_getpagesize();

typedef int os_dir_stream;
typedef int os_file_handle;
typedef int os_raw_file_handle;

static inline os_file_handle os_get_invalid_handle(void) {
  return -1;
}

typedef int korp_cond;
typedef int korp_mutex;
typedef int korp_rwlock;
typedef int korp_sem;
typedef int korp_tid;

#endif
