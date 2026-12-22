# QULES for C

C client library for the QULES native bundle on Windows x64, Linux x86-64 and
ARM64 (glibc 2.28+) and macOS 11+ (Intel or Apple silicon). No Julia
installation is needed.

## Use it with CMake

CMake is the way to install QULES for C. You need CMake 3.21 or later and
a C compiler. Put these two files in a new folder.

`CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.21...3.30)
project(my_program LANGUAGES C)

include(FetchContent)
FetchContent_Declare(qules
    URL https://github.com/open-dfo/QULES.jl/releases/download/0.1.8/qules-cpp.zip
    TLS_VERIFY TRUE)
FetchContent_MakeAvailable(qules)

add_executable(my_program main.c)
target_link_libraries(my_program PRIVATE qules::c)
```

`main.c`:

```c
#include <stdio.h>
#include "qules_client.h"

static double f(size_t n, const double *x, void *user_data) {
    return (x[0] - 1) * (x[0] - 1) + 10 * (x[1] + 2) * (x[1] + 2);
}

int main(void) {
    int rc = qules_client_init(QULES_BUNDLE_DIR);
    if (rc != QULES_CLIENT_OK) {
        fprintf(stderr, "%s (system error %lu)\n", qules_client_strerror(rc),
                qules_client_system_error());
        return 1;
    }

    qules_client_options opts = qules_client_default_options();
    opts.max_evals = 150;

    double x0[2] = {3.0, 1.0}, x_best[2];
    qules_client_result r = { x_best };
    rc = qules_client_optimize(f, NULL, 2, x0, &opts, &r);
    if (rc != QULES_CLIENT_OK) {
        fprintf(stderr, "%s\n", qules_client_strerror(rc));
        return 1;
    }
    printf("x = (%g, %g), f = %g, %zu evaluations\n", x_best[0], x_best[1],
           r.f_best, r.evals);
    return 0;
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
folder too, and pass its new path to `qules_client_init` instead of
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

## Options

`max_evals` (300), `delta0` (1.0), `delta_min` (1e-8), `delta_max` (100.0),
`verbose` (0), `rotation` (1). The ask/tell interface is declared in
[`include/qules_client.h`](include/qules_client.h).

## Test

From the repository root, with an unpacked bundle:

```sh
cmake -S bindings/tests -B build/tests -DQULES_BUNDLE_DIR=/path/to/qules-bundle
cmake --build build/tests --config Release
ctest --test-dir build/tests -C Release --output-on-failure
```
