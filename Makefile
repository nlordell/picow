PICO8 = pico8

export/pico8.wasm: export/cart.p8
	$(PICO8) $< -export "-w $(@:.wasm=.html)"
