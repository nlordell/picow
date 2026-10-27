#include <SDL3/SDL_error.h>

#include "path.h"

#ifdef SDL_PLATFORM_WINDOWS
#define PATH_SEP '\\'
#else
#define PATH_SEP '/'
#endif

char const *pw_basename(char const *path) {
  if (!path) {
    SDL_InvalidParamError("path");
    return NULL;
  }

  char const *base = SDL_strrchr(path, PATH_SEP);
  if (!base) {
    base = path;
  } else {
    base++;
  }

  return base;
}

bool pw_stripext(char *name, size_t sz, char const *path, char const *ext) {
  if (!name) {
    SDL_InvalidParamError("name");
    return false;
  }
  if (!sz) {
    SDL_InvalidParamError("sz");
    return false;
  }
  if (!path) {
    SDL_InvalidParamError("path");
    return false;
  }
  if (!ext) {
    SDL_InvalidParamError("ext");
    return false;
  }

  size_t plen = SDL_strlen(path);
  size_t elen = SDL_strlen(ext);
  size_t nlen = plen - elen;
  if (plen < elen || SDL_strcasecmp(path + nlen, ext)) {
    SDL_SetError("path does not have extension");
    return false;
  }

  if (nlen >= sz) {
    SDL_SetError("buffer is too small for name");
    return false;
  }

  SDL_strlcpy(name, path, nlen + 1);
  return true;
}

bool pw_hasext(char const *path, char const *ext) {
  if (!path) {
    SDL_InvalidParamError("path");
    return false;
  }
  if (!ext) {
    SDL_InvalidParamError("ext");
    return false;
  }

  size_t plen = SDL_strlen(path);
  size_t elen = SDL_strlen(ext);
  size_t nlen = plen - elen;
  return plen >= elen && !SDL_strcasecmp(path + nlen, ext);
}

bool pw_pathjoin(char *path, size_t sz, ...) {
  if (!path) {
    SDL_InvalidParamError("path");
    return false;
  }
  if (!sz) {
    SDL_InvalidParamError("sz");
    return false;
  }

  va_list ap;
  va_start(ap, sz);
  char const *start = path;
  for (char const *segment = va_arg(ap, char const *); segment;
       segment = va_arg(ap, char const *)) {
    if (!*segment) {
      continue;
    }

    if (path != start) {
      if (!(--sz)) {
        break;
      }
      *(path++) = PATH_SEP;
    }

    path[0] = '\0';
    size_t n = SDL_strlcat(path, segment, sz);
    if (n >= sz) {
      sz = 0;
      break;
    }

    path += n;
    sz -= n;
  }
  va_end(ap);

  if (!sz) {
    SDL_SetError("buffer is too small for final path");
    return false;
  }
  if (path == start) {
    SDL_SetError("empty path");
    return false;
  }

  return true;
}
