STBI_SRC = lib/stb/stbi.c
STBI_OBJ = $(patsubst %.c,%.o,$(STBI_SRC))

.PHONY: stbi
stbi: $(STBI_OBJ) ;

lib/stb/%.o: lib/stb/%.c
	$(CC) $(CFLAGS) -Wno-unused-function -c $< -o $@

.PHONY: clean-stbi
clean-stbi:
	rm -f $(STBI_OBJ)
