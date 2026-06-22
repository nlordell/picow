PICO8 ?= pico8

.PHONY: carts
carts: carts/pico8.p8.png ;

carts/%.p8.png: carts/%.p8
	$(PICO8) $< -export $@

carts/%.html carts/%.js carts/%.wasm: carts/%.w ;
carts/%.w: carts/%.p8
	$(PICO8) $< -export "-w $(@:.w=.html)"

.PHONY: clean-carts
clean-carts:
	rm -f carts/*.html carts/*.js carts/*.wasm carts/*.p8.png
