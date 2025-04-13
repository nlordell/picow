#ifndef _PICOW_H_
#define _PICOW_H_

#include <stdint.h>

struct pw_cart {
  char name[32];
  uint8_t rom[32 * 1024];
};

#endif
