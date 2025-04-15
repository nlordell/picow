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

typedef int os_dir_stream;
typedef int os_file_handle;
typedef int os_raw_file_handle;

static inline os_file_handle os_get_invalid_handle(void) {
  return -1;
}

static inline uint32_t os_getpagesize() {
  return 0;
}

struct timespec {
  int tv_sec;
  int tv_nsec;
};

struct stat {
  int st_dev;
  int st_ino;
  int st_mode;
  int st_nlink;
  int st_uid;
  int st_gid;
  int st_rdev;
  int st_size;
  int st_blksize;
  int st_blocks;
  struct timespec st_atim;
  struct timespec st_mtim;
  struct timespec st_ctim;

#define st_atimespec st_atim
#define st_mtimespec st_mtim
#define st_ctimespec st_ctim
};

static inline os_file_handle open(char const *p, int f, int m) {
  return -1;
}
static inline int read(os_file_handle fd, void *b, size_t n) {
  return -1;
}
static inline int stat(char const *p, struct stat *st) {
  return -1;
}
static inline int fstat(os_file_handle fd, struct stat *st) {
  return -1;
}
static off_t lseek(int fd, off_t o, int w) {
  return -1;
}
static inline int mkdir(char const *p, int m) {
  return -1;
}
static inline int rmdir(char const *p) {
  return -1;
}
static inline int unlink(char const *p) {
  return -1;
}
static inline char *getcwd(char *b, size_t n) {
  return NULL;
}
static inline int getentropy(void *b, size_t n) {
  return -1;
}

typedef unsigned int useconds_t;

static inline unsigned int sleep(unsigned int s) {
  return 0;
}
static inline int usleep(useconds_t us) {
  return -1;
}

typedef int korp_cond;
typedef int korp_mutex;
typedef int korp_rwlock;
typedef int korp_sem;
typedef int korp_tid;

#endif
