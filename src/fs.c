#include <SDL3/SDL_error.h>
#include <SDL3/SDL_log.h>

#include "fs.h"
#include "sysroot.h"

#define BUFFER_SIZE 1024

static uint8_t empty_bytes[] = {0};

static bool init_output(union pw_fs_node *node) {
  node->w.type = PW_FS_NODE_OUTPUT;
  node->w.data = SDL_malloc(BUFFER_SIZE);
  if (!node->w.data) {
    return false;
  }
  node->w.size = 0;
  node->w.capacity = BUFFER_SIZE;
  return true;
}

struct pw_fs *pw_fs_init(char const *tar) {
  struct pw_fs *fs = SDL_calloc(1, sizeof(*fs));
  if (!fs) {
    return NULL;
  }

  fs->tar = SDL_strdup(tar);
  if (!fs->tar) {
    goto error;
  }

  fs->root.entries = SDL_malloc(32 * sizeof(*fs->root.entries));
  if (!fs->root.entries) {
    goto error;
  }
  fs->root.capacity = 32;
  fs->root.entries[0] = SDL_calloc(1, sizeof(**fs->root.entries));
  if (!*fs->root.entries) {
    goto error;
  }
  fs->root.count++;
  SDL_strlcpy(fs->root.entries[0]->path, "data.pod", PW_FS_PATH_MAX);
  fs->root.entries[0]->node.r.type = PW_FS_NODE_STATIC;
  fs->root.entries[0]->node.r.data = pw_sysroot_pico8_data_pod.data;
  fs->root.entries[0]->node.r.size = pw_sysroot_pico8_data_pod.size;

  // TODO: read the tar and populate root...

  fs->dev.in.r.type = PW_FS_NODE_STATIC;
  fs->dev.in.r.data = empty_bytes;
  fs->dev.in.r.size = 0;
  if (!init_output(&fs->dev.out) || !init_output(&fs->dev.err)) {
    goto error;
  }
  fs->streams[0].node = &fs->dev.in;
  fs->streams[0].flags = PW_FS_STREAM_READ;
  fs->streams[1].node = &fs->dev.out;
  fs->streams[1].flags = PW_FS_STREAM_WRITE | PW_FS_STREAM_APPEND;
  fs->streams[2].node = &fs->dev.err;
  fs->streams[2].flags = PW_FS_STREAM_WRITE | PW_FS_STREAM_APPEND;

  return fs;

error:
  if (fs->root.entries) {
    for (size_t i = 0; i < fs->root.count; ++i) {
      SDL_free(fs->root.entries[i]);
    }
    SDL_free(fs->root.entries);
  }
  if (fs->dev.out.w.data) {
    SDL_free(fs->dev.out.w.data);
  }
  if (fs->dev.err.w.data) {
    SDL_free(fs->dev.err.w.data);
  }
  if (fs->tar) {
    SDL_free(fs->tar);
  }
  SDL_free(fs);
  return NULL;
}

void pw_fs_free(struct pw_fs *fs) {
  if (!fs) {
    SDL_InvalidParamError("fs");
    return;
  }

  if (fs->root.entries) {
    for (size_t i = 0; i < fs->root.count; ++i) {
      SDL_free(fs->root.entries[i]);
    }
    SDL_free(fs->root.entries);
  }
  SDL_free(fs->dev.out.w.data);
  SDL_free(fs->dev.err.w.data);

  SDL_free(fs->tar);
  SDL_free(fs);
}

bool pw_fs_sync(struct pw_fs *fs) {
  if (!fs) {
    return SDL_InvalidParamError("fs");
  }

  // TODO write entries to `fs->tar`
  return true;
}

static int cmp_path(void const *a, void const *b) {
  char const *path = a;
  struct pw_fs_entry const *const *entry = b;
  return SDL_strcmp(path, (*entry)->path);
}

static struct pw_fs_entry *find_entry(struct pw_fs *fs, char const *path) {
  struct pw_fs_entry **e = SDL_bsearch(path, fs->root.entries, fs->root.count,
                                       sizeof(*fs->root.entries), cmp_path);
  if (!e) {
    return NULL;
  }
  return *e;
}

static int cmp_entry(void const *a, void const *b) {
  struct pw_fs_entry const *const *ea = a;
  struct pw_fs_entry const *const *eb = b;
  return SDL_strcmp((*ea)->path, (*eb)->path);
}

static struct pw_fs_entry *add_entry(struct pw_fs *fs, char const *path) {
  struct pw_fs_entry *e = SDL_calloc(1, sizeof(*e));
  if (!e) {
    fs->err = PW_ENOMEM;
    return NULL;
  }

  size_t n = SDL_strlcpy(e->path, path, PW_FS_PATH_MAX);
  if (n >= PW_FS_PATH_MAX) {
    fs->err = PW_EINVAL;
    SDL_InvalidParamError("path");
    goto error;
  }

  e->node.w.type = PW_FS_NODE_BUFFER;
  e->node.w.data = SDL_malloc(BUFFER_SIZE);
  if (!e->node.w.data) {
    fs->err = PW_ENOMEM;
    goto error;
  }
  e->node.w.size = 0;
  e->node.w.capacity = BUFFER_SIZE;

  while (fs->root.count >= fs->root.capacity) {
    size_t capacity = SDL_max(fs->root.capacity, 16) * 2;
    if (capacity < fs->root.capacity) {
      fs->err = PW_ENOMEM;
      SDL_OutOfMemory();
      goto error;
    }

    void *entries =
        SDL_realloc(fs->root.entries, capacity * sizeof(*fs->root.entries));
    if (!entries) {
      fs->err = PW_ENOMEM;
      goto error;
    }

    fs->root.entries = entries;
    fs->root.capacity = capacity;
  }

  fs->root.entries[fs->root.count++] = e;
  SDL_qsort(fs->root.entries, fs->root.count, sizeof(*fs->root.entries),
            cmp_entry);

  fs->dirty = true;
  return e;

error:
  if (e->node.w.data) {
    SDL_free(e->node.w.data);
  }
  SDL_free(e);
  return NULL;
}

bool pw_fs_open(struct pw_fs *fs, char const *path, enum pw_fs_open_flag flags,
                pw_fd *fd) {
  if (!fs) {
    return SDL_InvalidParamError("fs");
  }
  if (!path) {
    fs->err = PW_EINVAL;
    return SDL_InvalidParamError("path");
  }
  if (!fd) {
    fs->err = PW_EINVAL;
    return SDL_InvalidParamError("fd");
  }

  int32_t f = 0;
  for (; f < PW_FS_STREAM_MAX && fs->streams[f].node; ++f) {
  }
  if (f >= PW_FS_STREAM_MAX) {
    fs->err = PW_EMFILE;
    return SDL_SetError("too many open files");
  }

  struct pw_fs_stream *s = &fs->streams[f];
  switch (flags & PW_O_ACCMODE) {
  case PW_O_RDONLY:
    if (flags & PW_O_TRUNC) {
      fs->err = PW_EINVAL;
      return SDL_InvalidParamError("flags");
    }
    s->flags = PW_FS_STREAM_READ;
    break;
  case PW_O_WRONLY:
    s->flags = PW_FS_STREAM_WRITE;
    break;
  case PW_O_RDWR:
    s->flags = PW_FS_STREAM_READ | PW_FS_STREAM_WRITE;
    break;
  default:
    fs->err = PW_EINVAL;
    return SDL_InvalidParamError("flags");
  }
  if (flags & PW_O_APPEND) {
    s->flags |= PW_FS_STREAM_APPEND;
  }

  struct pw_fs_entry *e = find_entry(fs, path);
  if (e && (flags & PW_O_CREAT) && (flags & PW_O_EXCL)) {
    fs->err = PW_EEXIST;
    return SDL_SetError("file already exists");
  }
  if (!e && !(flags & PW_O_CREAT)) {
    fs->err = PW_ENOENT;
    return SDL_SetError("file does not exist");
  }
  if (e && e->node.type == PW_FS_NODE_STATIC &&
      ((s->flags & PW_FS_STREAM_WRITE) || (flags & PW_O_TRUNC))) {
    fs->err = PW_EACCES;
    return SDL_SetError("cannot modify read-only file");
  }
  if (e && e->node.type == PW_FS_NODE_OUTPUT &&
      (s->flags & PW_FS_STREAM_READ)) {
    fs->err = PW_EACCES;
    return SDL_SetError("cannot read write-only file");
  }

  if (!e && !(e = add_entry(fs, path))) {
    return false;
  }

  s->node = &e->node;
  s->pos = 0;
  if (flags & PW_O_TRUNC) {
    e->node.w.size = 0;
  }

  *fd = f;
  return true;
}

struct pw_fs_stream *get_stream(struct pw_fs *fs, pw_fd fd) {
  if (!fs) {
    SDL_InvalidParamError("fs");
    return NULL;
  }
  if (fd < 0 || fd >= PW_FS_STREAM_MAX || !fs->streams[fd].node) {
    fs->err = PW_EBADF;
    SDL_InvalidParamError("fd");
    return NULL;
  }

  return &fs->streams[fd];
}

bool pw_fs_close(struct pw_fs *fs, pw_fd fd) {
  struct pw_fs_stream *s = get_stream(fs, fd);
  if (!s) {
    return false;
  }

  bool result = true;

  // We have some special handing for output streams (i.e. stdout and
  // stderr) where we write a final log message in case there are
  // pending bytes, even without a newline.
  if (s->node->type == PW_FS_NODE_OUTPUT && s->node->w.size) {
    if (s->node->w.data[s->node->w.size - 1] != '\n') {
      uint8_t *buffer = pw_fs_write(fs, fd, 1);
      if (!buffer) {
        result = false;
        goto close;
      }
      *buffer = '\n';
    }
    result = pw_fs_flush(fs, fd);
  }

close:
  SDL_zerop(s);
  return result;
}

bool pw_fs_seek(struct pw_fs *fs, pw_fd fd, int64_t offset,
                enum pw_fs_seek_whence whence) {
  struct pw_fs_stream *s = get_stream(fs, fd);
  if (!s) {
    return false;
  }

  struct pw_fs_node_static *r = &s->node->r;

  size_t pos;
  switch (whence) {
  case PW_SEEK_SET:
    pos = 0;
    break;
  case PW_SEEK_CUR:
    pos = s->pos;
    break;
  case PW_SEEK_END:
    pos = r->size;
    break;
  default:
    fs->err = PW_EINVAL;
    return SDL_InvalidParamError("whence");
  }

  if (offset > 0) {
    uint64_t uoffset = (uint64_t)offset;
    if (uoffset > SIZE_MAX - pos) {
      fs->err = PW_EINVAL;
      return SDL_InvalidParamError("offset");
    }
    pos += (size_t)uoffset;
  } else if (offset < 0) {
    uint64_t uoffset = -(uint64_t)offset;
    if (uoffset > pos) {
      fs->err = PW_EINVAL;
      return SDL_InvalidParamError("offset");
    }
    pos -= (size_t)uoffset;
  }

  s->pos = pos;
  return true;
}

uint8_t const *pw_fs_read(struct pw_fs *fs, pw_fd fd, uint32_t len,
                          uint32_t *sz) {
  struct pw_fs_stream *s = get_stream(fs, fd);
  if (!s) {
    return NULL;
  }
  if (!sz) {
    SDL_InvalidParamError("sz");
    return NULL;
  }

  if (!(s->flags & PW_FS_STREAM_READ)) {
    fs->err = PW_EBADF;
    SDL_SetError("cannot read from write-only file stream");
    return NULL;
  }

  struct pw_fs_node_static *r;
  switch (s->node->type) {
  case PW_FS_NODE_STATIC:
  case PW_FS_NODE_BUFFER:
    r = &s->node->r;
    break;
  default:
    fs->err = PW_EBADF;
    SDL_SetError("cannot read from write-only file entry");
    return NULL;
  }

  // In case we seeked past the end of the file, read nothing.
  if (s->pos >= r->size) {
    *sz = 0;
    return r->data + r->size;
  }

  size_t end = s->pos + (size_t)len;
  if (end < s->pos) {
    end = SIZE_MAX;
  }
  end = SDL_min(end, r->size);

  uint8_t const *buffer = r->data + s->pos;
  *sz = end - s->pos;

  s->pos = end;
  return buffer;
}

uint8_t *pw_fs_write(struct pw_fs *fs, pw_fd fd, uint32_t len) {
  struct pw_fs_stream *s = get_stream(fs, fd);
  if (!s) {
    return NULL;
  }

  if (!(s->flags & PW_FS_STREAM_WRITE)) {
    fs->err = PW_EBADF;
    SDL_SetError("cannot write to read-only file stream");
  }

  struct pw_fs_node_buffer *w;
  switch (s->node->type) {
  case PW_FS_NODE_BUFFER:
  case PW_FS_NODE_OUTPUT:
    w = &s->node->w;
    break;
  default:
    fs->err = PW_EBADF;
    SDL_SetError("cannot write to read-only file entry");
    return NULL;
  }

  // With the append flag, always move to the end of the file. This
  // matters when there are multiple file descriptors writing to the
  // same file.
  if (s->flags & PW_FS_STREAM_APPEND) {
    s->pos = w->size;
  }

  // If we write 0 bytes, just return right away, as we do not want
  // to resize the buffer in case we have seeked past EOF.
  if (!len) {
    return w->data + w->capacity;
  }

  size_t end = s->pos + (size_t)len;
  if (end < s->pos) {
    fs->err = PW_EFBIG;
    SDL_SetError("write past maximum file size");
    return NULL;
  }

  // Check if we need to grow our buffer.
  if (end > w->capacity) {
    size_t capacity = SDL_max(w->capacity * 2, end);
    uint8_t *data = SDL_realloc(w->data, capacity);
    if (!data) {
      fs->err = PW_EFBIG;
      return NULL;
    }

    w->data = data;
    w->capacity = capacity;
  }

  // POSIX requires holes to be filled with 0s (in case the file was
  // seeked past the end).
  if (s->pos > w->size) {
    SDL_memset(w->data + w->size, 0, s->pos - w->size);
  }

  uint8_t *buffer = w->data + s->pos;
  w->size = SDL_max(w->size, end);
  s->pos = end;

  fs->dirty = true;
  return buffer;
}

bool pw_fs_flush(struct pw_fs *fs, pw_fd fd) {
  struct pw_fs_stream *s = get_stream(fs, fd);
  if (!s) {
    return false;
  }

  struct pw_fs_node_buffer *b;
  switch (s->node->type) {
  case PW_FS_NODE_OUTPUT:
    b = &s->node->w;
    break;
  default:
    return true;
  }

  size_t offset = 0;
  for (size_t i = 0; i < b->size; ++i) {
    if (b->data[i] != '\n') {
      continue;
    }

    b->data[i] = '\0';
    SDL_Log("PICO-8 output: %s", b->data + offset);
    offset = i + 1;
  }

  b->size -= offset;
  if (offset && b->size) {
    SDL_memmove(b->data, b->data + offset, b->size);
  }

  return true;
}

enum pw_fs_errno pw_fs_errno(struct pw_fs *fs) {
  if (!fs) {
    SDL_InvalidParamError("fs");
    return PW_EOK;
  }

  return fs->err;
}
