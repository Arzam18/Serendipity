# Serendipity — native C++ port

This repository retains the original Java project unchanged. The native C++ files are grouped flat in the existing `Serendipity/` project directory beside the original Maven/Java tree. The Java sources remain unchanged. CMake also accepts a lowercase `serendipity/` directory or a flat source layout.

## Native implementation

- C++17 UCI executable.
- A native board representation, FEN handling, legal move generation, castling, en passant, all four promotions, repetition tracking, and perft.
- NNUE loader and feature mapping for the Java engine's 1,536-neuron, side-relative network format.
- Incrementally updated accumulators with a full refresh when a king changes input bucket.
- Alpha-beta/PVS search, quiescence, transposition table, move ordering, history/killer heuristics, and iterative deepening.
- ARM64 Advanced SIMD (NEON) code for NNUE accumulator updates and output inference.

The NNUE weights are not included in the original source ZIP. The original project obtains `net2.nnue` from the author's separate `Serendipity-Networks` repository. The Android workflow downloads that file, verifies that it contains the 16,567,312-byte serialized model payload, validates it with the native loader, and embeds it into the executable. The current Actions download is 16,567,360 bytes: the model payload is 16,567,312 bytes and the extra 48 trailing bytes are ignored, matching the original Java loader. No external network file is required when running the resulting Android binary.

## Build and tests

Host build without a network (move-generation tests only):

```sh
cmake -S . -B build-host -DCMAKE_BUILD_TYPE=Release
cmake --build build-host --parallel
./build-host/serendipity --selftest
```

Build with a local copy of `net2.nnue` embedded:

```sh
cmake -S . -B build-net -DCMAKE_BUILD_TYPE=Release -DNNUE_FILE=/path/to/net2.nnue
cmake --build build-net --parallel
```

`./build-net/serendipity` starts the UCI engine. For a host build without an embedded network, place `net2.nnue` in the working directory. `--perft N` runs perft without loading an NNUE file. `--nnue-test FILE` checks the loader and compares incremental accumulators with full refreshes on a set of moves.

The manual GitHub Actions workflow is `.github/workflows/build-android.yml`. It targets `arm64-v8a`, Android API 24, NDK r27c (`27.2.12479018`), and static libc++. It downloads the original `net2.nnue`, prints its exact byte count and SHA-256, runs the native loader and incremental-accumulator test against that official file on the host, then embeds it for the Android build. The C++ loader performs the authoritative architecture-size check and reports the actual and expected sizes if they differ. ARMv8-A AArch64 already includes NEON. This network uses 16-bit weights/activations; the implementation therefore uses 16-bit/32-bit NEON arithmetic rather than claiming an 8-bit `SDOT`/DotProd path that the network math does not directly support.

## UCI support

Implemented commands/options include `uci`, `isready`, `ucinewgame`, `position`, `go` (depth, movetime, nodes, clocks/increments, movestogo, infinite), `stop`, `quit`, `perft`, `eval`, `Hash`, `Threads`, and `NNUEFile`. The current native search supports one thread; `Threads` is intentionally limited to 1.

## Porting status and limitations

This is a first native C++ implementation of the engine, not a line-for-line translation of every Java class. The board/move-generation and NNUE feature layout were reconstructed and cross-checked against reference perft results and full accumulator refreshes. The search is a functional alpha-beta/PVS implementation, but it does not yet reproduce all of the Java engine's search details: Lazy SMP, the original continuation/capture-history system, exact SEE implementation, singular/multi-cut extensions, and the complete original time-management logic are not included. Consequently, matching the Java version's playing strength has **not** been established. Compare using paired games and the same time control/device before treating it as strength-equivalent.

The local tests in this porting environment used synthetic networks for Java/C++ bit-exact evaluation comparison. The GitHub workflow separately checks the official network file before cross-compiling. The Android ELF/NEON verification and DroidFish runtime/tournament strength still require the workflow to run and then on-device testing.

## License

The original project is AGPL-3.0. The native additions are provided under the same license; retain the repository's `LICENSE` when redistributing.
