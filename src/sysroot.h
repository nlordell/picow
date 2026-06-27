#ifndef _PICOW_SYSROOT_H_
#define _PICOW_SYSROOT_H_

#include <stddef.h>
#include <stdint.h>

struct pw_sysroot_data {
  size_t len;
  uint8_t data[];
};

extern struct pw_sysroot_data pico8_wasm;
extern struct pw_sysroot_data pico8_data_pod;
extern struct pw_sysroot_data unknown_p8_png;

#endif
