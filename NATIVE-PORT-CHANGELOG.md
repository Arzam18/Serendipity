# Native port changelog

Original Java source files are preserved byte-for-byte. Native C++ sources remain flat in the existing uppercase `Serendipity/` directory.

## Files

| File | Change |
|---|---|
| `CMakeLists.txt` | C++17 host/Android build; detects uppercase, lowercase, or flat native source layouts; optional embedded NNUE blob; CTest registration. |
| `.github/workflows/build-android.yml` | Manual Android ARM64 NEON build using NDK r27c/API 24; official network download/validation, embedded executable, ELF/static-libc++/NEON verification. |
| `Serendipity/engine.hpp` | Native board, NNUE, UCI, search, history, accumulator, and atomic TT declarations. |
| `Serendipity/chess.cpp` | Board/FEN state, Java-compatible Zobrist generation and incremental hash updates, legal move generation/order, non-mutating legality check, make/unmake, draw checks, UCI moves, perft. |
| `Serendipity/nnue.cpp` | Java-layout NNUE loading, feature mapping, incremental accumulators, per-search seven-bucket cache per perspective, and NEON inference. |
| `Serendipity/search.cpp` | Java-aligned TT payload/replacement, iterative deepening/aspiration, alpha-beta/PVS, quiescence, staged move ordering, histories, pruning/extensions/LMR, Lazy SMP, and Java-like time allocation. |
| `Serendipity/main.cpp` | UCI loop/options, parsing, Java-compatible WDL/normalized score reporting, perft/NNUE validation, and the original 46-position benchmark. |
| `Serendipity/uci_compat.hpp/.cpp` | Native `UCIOption`, `IntegerOption`, `StringOption`, registry and SPSA `Tunable` equivalents. |
| `Serendipity/network_blob.S.in` | Assembler template to embed the downloaded network into the executable. |
| `README-NATIVE.md` | Native build/test instructions, restored-feature inventory, UCI support, limits, and Java-vs-C++ validation procedure. |
| `NATIVE-PORT-CHANGELOG.md` | File-level record of native additions and restoration work. |
| `PORT-COVERAGE.md` | Class-by-class mapping for all 61 production Java source files, plus deliberate C++ API/ABI adaptations. |

## Follow-up fixes retained

- CMake source discovery recognizes the actual uppercase `Serendipity/` folder and common alternate layouts.
- NNUE validation accepts the serialized payload plus trailing bytes, matching Java's read-then-close behavior; undersized payloads still fail.
- Android workflow prints the downloaded network byte count and SHA-256 and performs the native network/accumulator validation before cross-compiling.
- Android verification checks AArch64 PIE, static libc++, and actual vector-register disassembly rather than requiring only two specific SIMD mnemonics.

## Search and compatibility restoration

- Restored/ported the original search pipeline's pruning and extension conditions, SEE thresholds, history gravity updates, killer handling, continuation histories at plies 1/2/4/6, TT move/capture/quiet selection, LMR/re-search behavior, and null-move verification.
- Matched Java's 10-byte logical TT entry layout, key signature fragment, depth encoding, replacement rule, and hashfull sampling. Atomic fragments are used in C++ to avoid undefined data races across Lazy SMP workers while retaining the same logical layout.
- Matched Java Zobrist PRNG seed/index mapping and incremental hash deltas for normal moves, captures, en passant, promotions, castling, side-to-move, castling rights, and null moves.
- Ported Java AccumulatorCache behavior: seven king-bucket accumulators per perspective, cached piece-square snapshots, and cache-delta updates when a search reaches/revisits a king bucket. A fresh cache is created per search invocation, matching Java AccumulatorStack lifecycle.
- Added a non-mutating king-safety legality test so search does not make/unmake every pseudo-legal move just to reject illegal candidates.
- Kept Searcher history tables alive across searches and reset them on `ucinewgame`, matching Java's thread-data lifecycle.
- Ported Java's 46-position benchmark and WDL/normalized-centipawn UCI output formulas.
- Corrected Java-compatible default clock and time-allocation conversions, including saturating double-to-int behavior.

## Validation notes

Host Release build, six perft reference cases, ASan/UBSan perft self-test, synthetic NNUE/incremental-accumulator/king-bucket-cache test, 46-position depth-1 benchmark, UCI depth-5 search, and two-thread depth-8 integration test passed in this restoration pass. Incremental hash and direct legality cross-checks were also run against independent reference paths. These tests do not prove identical Java/C++ search trees or playing strength. The updated Android binary and DroidFish runtime still need to be built/tested, followed by fixed-time Java-versus-C++ testing.


## Full-source API coverage pass

- Added native option abstractions and registry corresponding to Java `UCIOption`, `IntegerOption`, `StringOption`, and developer `Tunable`. Integer parsing accepts Java's leading-plus syntax and clamps to the configured bounds.
- Extended `MoveList` with Java-style `get`, `set`, `contains`, `indexOf`, boolean `add`/`addAll`, copy-constructor defaults, and coordinate-loading behavior. Coordinate text parsing now records syntactically valid moves without requiring legality, as Java does.
- Matched Java empty-move string representation (`nonenone`) for `Move.toString()`/`MoveList.toString()`; UCI bestmove continues to use `0000`.
- Matched `loadFromSan` append semantics and `StringUtil.afterSequence` index/empty handling.
- Added `PORT-COVERAGE.md`, mapping all 61 original production Java classes and explicitly listing language-level API/ABI differences.
- Restored the original Java `Move_Overhead` UCI option (default 100 ms, range 0–30000 ms) and wired its selected value into native search time management.
