PICO8 ?= pico8

.PHONY: carts
carts: carts/pico8.p8.png ;

carts/%.p8.png: carts/%.p8
	$(PICO8) $< -export $@

.PHONY: clean-carts
clean-carts:
	rm -f carts/*.p8.png
