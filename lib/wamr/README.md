# WebAssembly Micro Runtime

Code copied from [`bytecodealliance/wasm-micro-runtime#WAMR-2.2.0`](https://github.com/bytecodealliance/wasm-micro-runtime/tree/217ba3b10c41036f0e9727aa93c2a164dba35e5c).

## Custom Platform

Instead of using existing platform code, we implemented a minimal platform, stubbing out everything that isn't absolutely necessary. This allows us to tailor the WAMR interpreter such that it has _just_ enough features to run the PICO-8 runtime, while keeping it as easy as possible to port to other systems.

As a special note, we explicitly do **not** implement the `invokeNative` as it is ABI and architecture dependent, and WAMR provides `*_raw` variants for native functions that do not rely on platform specific behaviour (at the cost of being less convenient to use).
