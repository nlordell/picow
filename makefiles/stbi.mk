STBI_SRC = lib/stb/stbi.c
STBI_OBJ = $(patsubst %.c,%.o,$(STBI_SRC))

.PHONY: stbi
stbi: $(STBI_OBJ) ;

lib/stb/%.o: lib/stb/%.c
	$(CC) -c -o $@ $< $$(pkg-config SDL3 --cflags)

.PHONY: clean-stbi
clean-stbi:
	rm -f $(STBI_OBJ)
