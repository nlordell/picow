CC := arm-vita-eabi-gcc

PKGCONFIG := arm-vita-eabi-pkg-config
ARCH      := arm32
LDFLAGS   := $(shell $(PKGCONFIG) sdl3 --static --libs) -lm
