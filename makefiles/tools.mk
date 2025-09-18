tools/%.exe: tools/%.c
	$(CC) -o $@ $<

.PHONY: clean-tools
clean-tools:
	rm -f tools/*.exe
