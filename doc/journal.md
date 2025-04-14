# 14.4.2025

Nothing too exciting in the way of PICO-8 development, but we did settle on a PNG parsing library (`stb`) and now support extracting PICO-8 32kB roms from `.p8.png` files. It was mostly painless and not very interesting.

# 12.4.2025

Started looking into Wasm runtimes to use, in particular ones that are portable C. The leading candidate right now is WebAssembly Micro Runtime (WAMR). Note that it even has Emscripten library support, so we have way fewer imports to implement.

# 10.4.2025

Beutifying the exported JavaScript file yields some great results. In particular, it wasn't minified and instead just stripped of whitespace, making it legible. I was able to wrap imported and exported functions of the Wasm blob with some basic logging, making the process of reverse engineering what each of the imported functions are supposed to do.

# 8.4.2025

First thing that I tested was exporting different carts and seeing what changed in the output (including exporting multi-carts). What I discovered was:

- There are no changes to the exported HTML, JS, or Wasm (beyond small things like file names and cart data)
- The `_cartdat` is packed cart data, and for multi-carts the various individual carts get packed together
- The exported JS contains a `data.pod` file that is automatically added to the fake file system which contains the PICO-8 boot sequence

Mind you, the carts that I exported weren't very varied, so it is possible that PICO-8 analyzes the cart to determine what it needs to export, but I find that unlikely.
