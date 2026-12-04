# darks-jvm

A small JVM written in C++ for learning purposes. Originally a Visual Studio 2010
project for Windows; it now builds portably, so it also compiles and runs on
Linux and macOS.

## Supported features

* Class files and core library: class-file versions 45.0 to 55.0 (Java 1.0 to
  11) and a small built-in library for the core packages (`java.lang`,
  `java.util`, `java.io`, `java.nio`, `java.net`, `java.time`, ...), including
  the common JDK 9-11 additions: `List.of`/`Set.of`/`Map.of`/`Map.ofEntries`,
  `Collectors.toUnmodifiable*`, `Path.of`, `Files.readAllBytes`,
  `Files.readString` and `InputStream.readAllBytes`.
* Execution: a bytecode interpreter runs everything. Two optional JIT tiers can
  be enabled: the lightweight threaded-code JIT (`DARKS_JVM_JIT=1`, off by
  default) and the LLVM-backed tier built with `-DDARKS_JVM_LLVM_JIT=ON` (on by
  default in such builds, `DARKS_JVM_LLVM_JIT=0` disables it at run time).
  Instructions a tier does not handle fall back to the interpreter at the same
  pc.
* Garbage collection: non-moving mark-sweep heap. The default `cms` collector
  traces and sweeps on a marker thread while the mutator runs (stop-the-world
  only for the initial and final marks); `DARKS_JVM_GC_IMPL=marksweep` selects
  the sliced stop-the-world collector, and `DARKS_JVM_GC=0` disables automatic
  collection.
* Threads: Java threads are coroutines scheduled onto a fixed pool of carrier
  threads (M:N); blocking calls (`Thread.sleep`, `Thread.join`, `Object.wait`,
  contended monitors) suspend the coroutine, not a carrier. The default is one
  carrier per usable CPU (capped at 16); `DARKS_JVM_MP=N` selects a count, and
  `DARKS_JVM_MP=1` (or `single`) keeps the deterministic single-thread mode.
* Class path and JARs: `-cp`/`-classpath`, `DARKS_JVM_CLASSPATH`, and `-jar`
  for executable (Spring Boot fat) jars.
* Applications: `examples/spring-petclinic/run.sh` builds and runs Spring
  PetClinic 2.7.3 on the VM and smoke-checks a few pages.
* Platforms: the same CMake sources build on Linux, macOS and Windows; Windows
  is supported with MinGW-w64/MSYS2 and MSVC 2015+, with `native.dll` next to
  the launcher (see the build sections below). The macOS build has been
  compiled on a Mac (darwin) with Temurin 17 and its ctest suite run serially.
* Tests: `ctest` covers 194 tests in a default Linux build and 216 with
  `-DDARKS_JVM_LLVM_JIT=ON`: unit tests plus Java 11 language/API/library,
  reflection, JNI, class loading, GC (CMS and mark-sweep), threading, JIT and
  LLVM-tier runs, and end-to-end examples.

## Requirements

| Platform | Compiler | Extra packages |
|----------|----------|----------------|
| Linux    | GCC/Clang (C++11) | `cmake`, `libffi-dev`, a JDK (`javac`) for the tests |
| macOS    | Apple Clang (C++11) | `cmake`, `libffi` (`brew install libffi`), a JDK |
| Windows  | MSVC 2015+ or MinGW-w64 GCC (C++11) | `cmake`, libffi, a JDK |

CMake 3.10 or newer is required. The JDK is only needed to compile the small
Java runtime and the test programs; the VM itself does not use it.

## Build

### Linux

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Artifacts:

* `build/bin/darks-jvm`
* `build/lib/libnative.so`
* `build/classes/` (compiled Java runtime and tests)

### macOS

```bash
brew install libffi cmake
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH="$(brew --prefix libffi)"
cmake --build build -j
```

Artifacts:

* `build/bin/darks-jvm`
* `build/lib/libnative.dylib`

The executable is linked with an RPATH of `@loader_path/../lib`, so it finds
`libnative.dylib` next to it when run from `build/bin/`.

### Windows (MinGW-w64 / MSYS2)

From an MSYS2 *MINGW64* shell:

```bash
pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake \
      mingw-w64-x86_64-ninja mingw-w64-x86_64-libffi \
      mingw-w64-x86_64-zlib mingw-w64-x86_64-pcre2
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Artifacts (all in `build/bin`):

* `darks-jvm.exe`
* `darksvm.dll` (VM core)
* `native.dll` (JNI natives)

Keep the three files in the same directory; the launcher looks for
`native.dll` next to the executable, then in `<exe dir>/../lib`, then in
`DARKS_JVM_NATIVE_PATH` and `PATH`. `libstdc++-6.dll`, `libgcc_s_seh-1.dll` and
`libwinpthread-1.dll` from `mingw64\bin` must be on `PATH` (an MSYS2 shell
sets this up already).

The test suite builds with a native MinGW build and needs a Windows JDK (for
`javac` and `include/win32/jni_md.h`). When *cross*-compiling the whole project
from another host for Windows, the suite cannot link against the host JDK; it
is skipped unless a JDK for the target platform is available
(`-DDARKS_JVM_BUILD_TESTS=OFF` builds only the VM).

### Windows (MSVC)

From a *Developer Command Prompt*:

```bat
cmake -S . -B build -G "Visual Studio 16 2019" -A x64 ^
      -DCMAKE_PREFIX_PATH=C:\vcpkg\installed\x64-windows
cmake --build build --config Release
```

Artifacts (in `build/bin/Release` and `build/lib/Release`):

* `darks-jvm.exe`
* `darksvm.dll`
* `native.dll`

## Run

```bash
# Run a class from a directory
build/bin/darks-jvm -cp build/classes Hello

# Dump the parsed structure of a class file
build/bin/darks-jvm -cp build/classes --dump Hello

# Use the environment variable instead of -cp
DARKS_JVM_CLASSPATH=build/classes build/bin/darks-jvm Hello
```

Exit codes:

| Code | Meaning |
|------|---------|
| 0 | success |
| 2 | invalid command line usage |
| 3 | internal/VM error |
| 4 | main class not found |

On Windows use `set DARKS_JVM_CLASSPATH=...` and `;` as the path separator.

## Tests

```bash
ctest --test-dir build --output-on-failure
```

The suite contains unit tests for the platform layer and class-file parsing
plus program-level tests: Java 11 language/API/library, reflection, JNI, class
loading, GC (CMS and mark-sweep), threading, JIT and LLVM-tier runs, and the
example programs. A default Linux build has 194 tests; `-DDARKS_JVM_LLVM_JIT=ON`
adds the LLVM-tier comparisons for 216 tests in total.

The all-in-one helper configures, builds and runs every check:

```bash
scripts/verify.sh
```

AddressSanitizer build:

```bash
BUILD_DIR=build-asan DARKS_JVM_ASAN=ON scripts/verify.sh
```

## macOS notes

The Linux build and the full test suite have been verified. The macOS build
uses the same sources and CMake logic (Apple Clang, `libnative.dylib`,
`@loader_path/../lib` RPATH, `-undefined dynamic_lookup` for the native library)
and has been built and tested on a Mac (darwin) with Temurin 17, including a
serial run of the ctest suite. To reproduce it:

```bash
git clone <repo-url> darks-jvm
cd darks-jvm
brew install libffi cmake
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH="$(brew --prefix libffi)"
cmake --build build -j
ctest --test-dir build --output-on-failure
build/bin/darks-jvm -cp build/classes Hello
```

## License

See [LICENSE](LICENSE).
