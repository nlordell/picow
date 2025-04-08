# 8.4.2025

First thing that I tested was exporting different carts and seeing what changed in the output (including exporting multi-carts). What I discovered was:

- There are absolutely no changes to the exported HTML or WASM (beyond small things like file names)
- The `_cartdat` is packed cart data, and for multi-carts the various individual carts get packed together
- The rest of the JS runtime is identical regardless of the exported cart

Mind you, the carts that I exported weren't very varied, so it is possible that PICO-8 analyzes the cart to determine what it needs to export, but I find that unlikely.
