# Serendipity — native C++ port

The original Java project is retained in this repository without source edits. The native implementation is grouped flat in the existing uppercase `Serendipity/` directory beside the Maven project. CMake also accepts lowercase `serendipity/` or a flat native-source layout.

## Porting objective and status

The C++ implementation is a language adaptation of the original Java engine, not a new search design. See [`PORT-COVERAGE.md`](PORT-COVERAGE.md) for a class-by-class map of all 61 production Java source files to native equivalents and the explicitly documented language/ABI adaptations. The native code now includes the original engine's principal search pipeline and its major heuristics: iterative deepening and aspiration windows, alpha-beta/PVS, quiescence, the transposition table's 10-byte logical entry layout and replacement policy, staged move ordering, TT move/captures/killer/quiet ordering, SEE capture ordering and pruning, reverse futility pruning, null-move pruning with high-depth verification, razoring, futility pruning, late-move pruning/reductions, singular extensions, butterfly/from-to history, capture history, 1/2/4/6-ply continuation history, killer moves, Lazy SMP, and the original time-allocation formula.

Additional compatibility work includes Java-compatible Zobrist key generation and incremental hash updates, Java-compatible WDL and normalized-centipawn UCI reporting, persistent per-thread history tables across searches, the original 46-position `bench` suite, FEN/UCI move handling, draw/repetition checks, and a non-mutating king-safety legality test. Move generation and perft are checked against standard reference positions.

This is intended to preserve the Java engine's algorithms, heuristic formulas, search conditions, network layout, and UCI behavior while using C++ data structures and synchronization. It is **not yet a formal proof of 100% behavioral identity**: language-specific integer/overflow semantics, multi-thread scheduling, TT races, move-order tie behavior, and remaining implementation details can affect node counts and selected moves. The controlled comparison described below is still required before calling the two builds fully equivalent or claiming a strength result. The Java diagnostic classes, option helpers and SPSA `Tunable` helper are represented by native debug and UCI compatibility utilities.

## Native implementation

- C++17 UCI executable.
- Board/FEN state, legal move generation, castling, en passant, all promotions, repetition/draw detection, UCI move conversion, and perft.
- Java-compatible deterministic Zobrist keys and incremental make/unmake/null-move hashing.
- NNUE loader and feature mapping for the Java engine's 1,536-neuron, side-relative network format.
- Incremental accumulators plus Java-style per-search cache of seven king-input buckets for each perspective; cached accumulators are updated by board-piece deltas when a bucket is revisited.
- ARM64 Advanced SIMD (NEON) code for NNUE accumulator updates and output inference.
- Java-style search histories and persistent Searcher state between moves; `ucinewgame` resets them.
- Lazy SMP with a shared, atomic 10-byte-logical-entry transposition table.
- Native UCI output includes depth, seldepth, nodes, nps, hashfull, normalized cp or mate, WDL, time, and PV. Generic `UCIOption`, `IntegerOption`, `StringOption`, registry and developer `Tunable` adapters are available in `uci_compat.hpp/.cpp`.

## Network

The original source archive does not include the NNUE weights. The Java project obtains `net2.nnue` from the author's separate `Serendipity-Networks` repository. The Android workflow downloads that file, validates it with the native loader, and embeds it into the executable. Its model payload is 16,567,312 bytes; the current official file is 16,567,360 bytes, with 48 trailing bytes ignored as the Java loader does. No external network file is required at runtime for the resulting embedded-network Android executable.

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

`./build-net/serendipity` starts the UCI engine. For a host build without an embedded network, place `net2.nnue` in the working directory. `--perft N` runs perft without loading an NNUE file. `--nnue-test FILE` checks network loading and compares incremental accumulators against full refreshes. `bench [depth]` runs the engine's 46 fixed benchmark positions.

The manual GitHub Actions workflow is `.github/workflows/build-android.yml`. It targets `arm64-v8a`, Android API 24, NDK r27c (`27.2.12479018`), and static libc++. It downloads and validates the official NNUE file on the host, then embeds it for the Android build. ARMv8-A AArch64 includes NEON. The network uses 16-bit weights/activations, so this build uses 16/32-bit NEON arithmetic; it does not claim an 8-bit `SDOT`/DotProd implementation.

## UCI support

Implemented commands include `uci`, `isready`, `ucinewgame`, `position`, `go` (depth, movetime, nodes, clocks/increments, movestogo, infinite), `stop`, `quit`, `perft`, `eval`, `bench`, `option`, `showvalues`, and `d`. Options are `nnuefile`, `Threads`, and `Hash`. The original 100 ms `Move_Overhead` remains an internal time-manager constant, as in Java; it is not exposed as a UCI option. The requested thread count is capped to the available hardware/runtime limit (maximum 256 native workers), rather than attempting to create the Java option's theoretical maximum of 1,048,576 threads.

## Validation completed for this restoration pass

- Fresh host Release CMake/Ninja configure and build passes.
- All six bundled perft reference positions pass.
- AddressSanitizer/UndefinedBehaviorSanitizer host build and perft self-test pass.
- Synthetic non-zero-network NNUE loading, incremental accumulator parity, and king-bucket cache parity against full refresh pass.
- The original 46-position bench completes at depth 1 and emits 46 `bestmove` records.
- UCI handshake and `isready` protocol smoke test pass. Earlier integration validation also completed WDL/normalized-score info output, depth-5 one-thread search, and depth-8 two-thread search with a synthetic test network.
- Incremental Zobrist hash was checked against full recomputation during move/undo and null-move sequences; direct legality was checked against the prior make/unmake legality test path.

The current tests demonstrate internal consistency and API compatibility behavior, not equivalence of playing strength. The original Java source was not executed for a live side-by-side differential run in this build environment (Maven and the Java test dependencies are unavailable). The official network was validated in the earlier successful Android workflow; this restoration pass used a synthetic all-zero network for deterministic local integration tests. The Android NDK build and on-device DroidFish tests must be rerun against this updated source.

## Comparing Java and C++

For a fair comparison, use the original Java build and native C++ build on the same host, with the same `net2.nnue`, one thread, equal Hash, identical FENs, and the same fixed time control. First compare evaluation and best move/PV at fixed depths; then compare depth/nodes/NPS at fixed time; finally run paired games for playing strength. The C++ port may be faster, but that must be measured rather than inferred from the language.

## License

The original project is AGPL-3.0. The native additions are provided under the same license; retain the repository's `LICENSE` when redistributing.
