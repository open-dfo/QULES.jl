# QULES for C++

Header-only C++17 binding for the QULES native bundle on Windows x64, Linux
x86-64 and ARM64 (glibc 2.28+) and macOS 11+ (Intel or Apple silicon). No
Julia installation is needed.

On Linux the program must also run with a libstdc++ from GCC 12 or newer
(`GLIBCXX_3.4.30`). RHEL, Rocky and AlmaLinux 8 and 9, Ubuntu 20.04 and Debian
11 ship an older one; see [Troubleshooting](#troubleshooting).

## Use it with CMake

CMake is the way to install QULES for C++. You need CMake 3.21 or later and
a C++17 compiler. Put these two files in a new folder.

`CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.21...3.30)
project(my_program LANGUAGES CXX)

include(FetchContent)
FetchContent_Declare(qules
    URL https://github.com/open-dfo/QULES.jl/releases/download/0.1.8/qules-cpp.zip
    TLS_VERIFY TRUE)
FetchContent_MakeAvailable(qules)

add_executable(my_program main.cpp)
target_link_libraries(my_program PRIVATE qules::cpp)
```

`main.cpp`:

```cpp
#include <cstdio>
#include <exception>
#include <vector>
#include <qules/qules.hpp>

int main() {
    try {
        qules::Runtime rt(QULES_BUNDLE_DIR);

        qules::Options opts;
        opts.max_evals = 150;

        auto f = [](const std::vector<double>& x) {
            return (x[0] - 1) * (x[0] - 1) + 10 * (x[1] + 2) * (x[1] + 2);
        };
        qules::Result r = qules::optimize(f, {3.0, 1.0}, opts);
        std::printf("x = (%g, %g), f = %g, %zu evaluations\n", r.x_best[0],
                    r.x_best[1], r.f_best, r.evals);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
```

Build and run it from that folder:

```sh
cmake -S . -B build
cmake --build build --config Release
./build/my_program                  # Visual Studio: build\Release\my_program.exe
```

The first configure downloads the native library for your platform (about 80 MB)
from the same release, checks its SHA-256 and unpacks it into
`build/_deps/qules-bundle`. Later builds use that copy. The target defines
`QULES_BUNDLE_DIR` as the path of that folder.

## Running the program

The library is loaded when the program runs, so the bundle folder must still
exist then. Deleting `build` removes it.

To move the program to another machine of the same platform, copy the bundle
folder too, and pass its new path to `qules::Runtime` instead of
`QULES_BUNDLE_DIR`. On Linux and macOS the folder must be writable the first
time, because library symlinks are created in it.

## Troubleshooting

- **No internet access.** Download `qules-cpp.zip` and
  `qules-bundle-<platform>.zip` from the
  [0.1.8 release](https://github.com/open-dfo/QULES.jl/releases/tag/0.1.8) on
  another machine, unzip each into its own folder, and configure with
  `-DFETCHCONTENT_SOURCE_DIR_QULES=/path/to/qules-cpp -DQULES_BUNDLE_DIR=/path/to/qules-bundle`.
- **Certificate error while downloading.** Some CMake builds, such as the one in
  Strawberry Perl, find no certificate store. Add
  `-DCMAKE_TLS_CAINFO=/path/to/ca-bundle.crt`.
- **Long paths on Windows.** Without long path support, keep the path of `build`
  under 110 characters.
- **MinGW on Windows.** A program that has loaded the compiler's
  `libstdc++-6.dll` or `libgcc_s_seh-1.dll` cannot use the library: calls fail
  (`qules_optimize_c returned -2`) or the program stops with
  `EXCEPTION_ACCESS_VIOLATION`, because Julia's DLLs use those copies instead
  of their own. `qules::cpp` therefore links both runtimes into your program
  (`-static-libgcc -static-libstdc++`); pass the same flags if you build
  without the CMake target. If another DLL your program uses loads
  `libstdc++-6.dll`, build with MSVC instead, which is not affected.
- **`GLIBCXX` version not found on Linux.** The program stops with this message
  (the system's path and the version number can differ):

  ```text
  qules: cannot load .../lib/libqules.so: /lib64/libstdc++.so.6: version `GLIBCXX_3.4.26' not found (required by .../lib/julia/libjulia-internal.so.1.12)
  ```

  The program has already loaded the system's libstdc++, which is older than the
  one QULES needs. Preload the newer copy in the bundle:

  ```sh
  LD_PRELOAD=$(echo build/_deps/qules-bundle/lib/julia/libstdc++.so.6.*) ./build/my_program
  ```

  If you copied the bundle folder elsewhere, use its path instead.

## Options

`max_evals` (300), `delta0` (1.0), `delta_min` (1e-8), `delta_max` (100.0),
`verbose` (false), `rotation` (true).

Ask/tell interface:

```cpp
qules::Session s({3.0, 1.0}, opts);
std::vector<double> x;
while (s.ask(x)) s.tell(f(x));
qules::Result r = s.best();
```

## Test

From the repository root, with an unpacked bundle:

```sh
cmake -S bindings/tests -B build/tests -DQULES_BUNDLE_DIR=/path/to/qules-bundle
cmake --build build/tests --config Release
ctest --test-dir build/tests -C Release --output-on-failure
```
