# 12.10.2026

Looking at the exported Emscripted glue code, it encodes the pixel format as `0x86462004` which is `SDL_PIXELFORMAT_RGBA8888` - an endian-independent pixel format. For example, the PICO-8 baby blue is encoded as:

```
[0x29, 0xad, 0xff, 0xff]
#ffffad29 r=29 g=ad b=ff a=ff
```

However, this contradicts my understanding of SDL pixel formats. From the docs:

> Names with a bit count per component, such as ARGB8888 [...], are "packed" into an appropriately-sized integer in the platform's native endianness. For example, ARGB8888 is a sequence of 32-bit integers; in each integer, the most significant bits are alpha, and the least significant bits are blue. On a little-endian CPU such as x86, the least significant bits of each integer are arranged first in memory, but on a big-endian CPU such as s390x, the most significant bits are arranged first. Use these names if the property of a format that is important to you is the meaning of each bit position within a native-endianness integer.

Which suggests, given the mask and pixel order, should be `ABGR8888` instead. Use the correct value `0x86762004` instead of just copying what the Emscripten glue code does, we can revert it in case it causes issues with the actual PICO-8 engine once we get there.

# 02.10.2026

I figured out that PICO-8 is built with Emscripten using the [SDL 1.3 built-in](https://github.com/emscripten-core/emscripten/tree/main/system/include/SDL). We can use the headers to understand memory layout of the various pieces used by PICO-8. I noticed that:

- AFAICT, it should only care about keyboard and mouse events (as joysticks are handled seprately with the "ASM constants" from JavaScript)
- It has very simple interactions, and most of the work will be stubbing the glue code related to Emscripten itself (like filesystem things) as well as the game controller and audio bridge

# 22.09.2026

We can use `wasm2c` instead of embedding a WASM runtime: it is not only faster, but easier to build and glue together.

# 21.06.2026

Rebooting development of this project. Some things I've decided to change:

- Do not use a PICO-8 boot cart, but just implement a simple game selector in SDL itself.
- Go "SDL-only", don't separate PICO-8 into a separate library; this is adding of lot of cognitive overhead and one of the reasons I shied away from working on the project in the past (I am not a C development, and had a hard time making good architectural decisions). I'm just going to stick it all in a `main.c` and :pray:.
- Update to more recent dependencies (in particular the WAMR version we use is particularly outdated).

# 24.04.2025

It looks like PICO-8 _does_ support labels with the extended colors (as a fun fact, it uses the characters `g` to `v` to encode the colors from the secret palette. This means that, unfortunately, we cannot use a pure PICO-8 boot cart, as we cannot guarantee we will be able to display all the colors necessary for a splash image.

# 21.04.2025

Implementing a cart loader in PICO-8 would be ideal - we can use the existing runtime to control everything from drawing to reading the file system. The current idea is to have special `$/` paths for loading system data (such as file lists and PNG labels for carts). There are some open questions about how this would work with the secret palette, so some additional investigation is needed.

# 20.04.2025

After some painful debugging, I figured out that `invokeNative` implementation in WAMR relied on platform and ABI specific semantics, and that `invokeNative_general.c` implementation was not portable. Instead, there is a `_raw` variant for native functions where the arguments and returns need to be manually setup and extracted, but this is portable and doesn't rely on platform specifics - so I will use this instead. Note that I stubbed out the `invokeNative` implementation so that you get runtime errors if you try and use it.

# 14.04.2025

Nothing too exciting in the way of PICO-8 development, but we did settle on a PNG parsing library (`stb`) and now support extracting PICO-8 32kB roms from `.p8.png` files. It was mostly painless and not very interesting.

# 12.04.2025

Started looking into Wasm runtimes to use, in particular ones that are portable C. The leading candidate right now is WebAssembly Micro Runtime (WAMR). Note that it even has Emscripten library support, so we have way fewer imports to implement.

# 10.04.2025

Beutifying the exported JavaScript file yields some great results. In particular, it wasn't minified and instead just stripped of whitespace, making it legible. I was able to wrap imported and exported functions of the Wasm blob with some basic logging, making the process of reverse engineering what each of the imported functions are supposed to do.

# 8.04.2025

First thing that I tested was exporting different carts and seeing what changed in the output (including exporting multi-carts). What I discovered was:

- There are no changes to the exported HTML, JS, or Wasm (beyond small things like file names and cart data)
- The `_cartdat` is packed cart data, and for multi-carts the various individual carts get packed together
- The exported JS contains a `data.pod` file that is automatically added to the fake file system which contains the PICO-8 boot sequence

Mind you, the carts that I exported weren't very varied, so it is possible that PICO-8 analyzes the cart to determine what it needs to export, but I find that unlikely.
