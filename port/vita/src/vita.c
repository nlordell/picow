#include <psp2/power.h>

// By default the VitaSDK only allocates a small stack for the main thread
// which is not enough for the PICO-8 engine. Specify a larter stack, 1 MiB
// should be more than enough, and we can grow it if needed.
unsigned int sceUserMainThreadStackSize = 1024 * 1024;

// The Vita runs applications at 333 MHz by default, bump up our clock
// speed to get some more performance. Failing to change the clocks isn't
// fatal, we just runs slower.
__attribute__((constructor)) static void vita_set_clocks(void) {
  scePowerSetArmClockFrequency(444);
  scePowerSetBusClockFrequency(222);
  scePowerSetGpuClockFrequency(222);
  scePowerSetGpuXbarClockFrequency(166);
}
