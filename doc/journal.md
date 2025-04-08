# 8.4.2025

First thing that I tested was exporting different carts and seeing what changed in the output (including exporting multi-carts). What I discovered was:

- There are no changes to the exported HTML, JS, or WASM (beyond small things like file names and cart data)
- The `_cartdat` is packed cart data, and for multi-carts the various individual carts get packed together
- The exported JS contains a `data.pod` file that is automatically added to the fake file system which contains the PICO-8 boot sequence

Mind you, the carts that I exported weren't very varied, so it is possible that PICO-8 analyzes the cart to determine what it needs to export, but I find that unlikely.
