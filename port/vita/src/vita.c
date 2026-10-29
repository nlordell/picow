// By default the VitaSDK only allocates a small stack for the main thread
// which is not enough for the PICO-8 engine. Specify a larter stack, 1 MiB
// should be more than enough, and we can grow it if needed.
unsigned int sceUserMainThreadStackSize = 1024 * 1024;
