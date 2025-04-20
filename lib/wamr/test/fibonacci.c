#include <stdint.h>

extern void lognumber(int32_t n);
extern int maxint;

extern int32_t fibonacci(int32_t i) {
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

    if (result > maxint) {
      // overflow
      return -1;
    }
  }

  return (int32_t)result;
}
