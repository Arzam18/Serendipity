# Native port changelog

Original Java source files were not modified. The follow-up CMake repair uses the actual uploaded repository layout: the native C++ files are in the existing uppercase `Serendipity/` project folder, not lowercase `serendipity/`. The Android workflow now verifies that exact source layout and runs the official-network accumulator check after download.

Native files and build metadata:

| File | Change |
|---|---|
| `CMakeLists.txt` | C++17 host/Android build; detects the repository’s actual uppercase `Serendipity/` native source folder (also accepts lowercase and flat layouts); optional embedded NNUE blob; CTest registration. |
| `.github/workflows/build-android.yml` | Manual Android ARM64 NEON build using NDK r27c/API 24; downloads and validates the official `net2.nnue` with the native accumulator test, embeds it; validates ELF, static libc++, and NEON output. |
| `Serendipity/engine.hpp` | Shared native engine, board, NNUE, UCI, TT, and search declarations. |
| `Serendipity/chess.cpp` | Board/FEN state, Zobrist hashing, legal move generation, make/unmake, draw checks, UCI moves, perft. |
| `Serendipity/nnue.cpp` | Java-layout NNUE loading, feature mapping, accumulator refresh/incremental updates, NEON inference. |
| `Serendipity/search.cpp` | Transposition table, iterative deepening, alpha-beta/PVS, quiescence and move-ordering heuristics. |
| `Serendipity/main.cpp` | UCI loop, options, time/node/depth parsing, perft and NNUE structural tests. |
| `Serendipity/network_blob.S.in` | Assembler template to embed the downloaded network into the executable. |
| `README-NATIVE.md` | Native build instructions, supported UCI commands, and explicit porting limitations. |
| `NATIVE-PORT-CHANGELOG.md` | Per-file change record. |


## Follow-up: NNUE workflow diagnostics

- Removed the silent shell equality assertion on the downloaded network size.
- The workflow now prints the exact downloaded byte count, expected native layout size, and SHA-256 before validating the network.
- Split official NNUE loading/incremental-accumulator validation into its own step, preserving the C++ loader error output and returning its failure code.
- This distinguishes download/size mismatch from NNUE parsing or accumulator-validation failures; it does not bypass the native loader's exact-size validation.


## NNUE trailing-byte compatibility fix

| File | Change |
|---|---|
| `Serendipity/nnue.cpp` | Accepts files containing at least the 16,567,312-byte serialized tensor payload; ignores trailing bytes, matching the original Java loader's read-then-close behavior. Files shorter than the payload still fail with an explicit size error. |
| `.github/workflows/build-android.yml` | Validates the minimum model payload, reports actual file size and trailing-byte count, and no longer treats valid trailing bytes as a download failure. |
| `README-NATIVE.md` | Documents the 48-byte difference between the official file length and the Java model payload. |
