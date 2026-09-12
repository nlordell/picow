tools/%.exe: tools/%.c
	$(CC) $(CFLAGS) $< -o $@

.PHONY: clean-tools
clean-tools:
	rm -f tools/*.exe
