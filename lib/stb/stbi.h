#include <SDL3/SDL_stdinc.h>

#define STBI_ONLY_PNG
#define STBI_MAX_DIMENSIONS (160 * 205)
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_LINEAR
#define STBI_NO_STDIO
#define STBI_NO_THREAD_LOCALS
#define STBI_MALLOC(sz) SDL_malloc(sz)
#define STBI_REALLOC(p, sz) SDL_realloc(p, sz)
#define STBI_FREE(p) SDL_free(p)
#include "./stb_image.h"
