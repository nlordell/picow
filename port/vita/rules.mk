TITLE   := picow
TITLEID := PICO00008

port: $(TARGET)/picow.vpk

$(TARGET)/picow.vpk: $(TARGET)/eboot.bin $(TARGET)/param.sfo
	vita-pack-vpk -s $(TARGET)/param.sfo -b $(TARGET)/eboot.bin $@

$(TARGET)/eboot.bin: $(TARGET)/picow.velf
	vita-make-fself -s $(TARGET)/picow.velf $@

$(TARGET)/param.sfo:
	vita-mksfoex -s TITLE_ID=$(TITLEID) "PICO-w" $@

$(TARGET)/picow.velf: $(TARGET)/picow.elf
	vita-elf-create $(TARGET)/picow.elf $@

$(TARGET)/picow.elf: $(OBJ) $(OUT)/port/vita/src/vita.o
	@ echo "CC\t$@"
	@ $(CC) $^ -o $@ $(LDFLAGS)

$(OUT)/port/vita/src/vita.o: port/vita/src/vita.c
	@ echo "CC\t$@"
	@ mkdir -p $(dir $@)
	@ $(CC) $(CFLAGS) -c $< -o $@
