#!/bin/bash
# Build the C and C++ binding tests through the CMake package (qules-cpp.zip),
# as users do, and run them against the native bundle inside a wheel, unpacked
# as a release archive is: without symlinks, which the bindings recreate from
# symlinks.txt.
#   bash .github/scripts/c_cpp_test.sh PYTHON bindings/python/dist/pyqules-*.whl
set -euo pipefail

python=$1
wheel=$2
work=$(mktemp -d)
exe=
case "$(uname -s)" in
    Linux|Darwin) ;;
    *)  # gcc on Windows; release.yml builds the package with MSVC.
        export CMAKE_GENERATOR=Ninja CC=gcc CXX=g++
        exe=.exe; work=$(cygpath -m "$work") ;;
esac

# One fresh copy of the bundle per binding test, and one for the programs that
# take it from the QULES_BUNDLE_DIR definition. The stress tests reuse them.
for name in test_c test_cpp definition; do
    "$python" -m zipfile -e "$wheel" "$work/$name-wheel"
done

"$python" .github/scripts/cpp_write_package.py ci "$work/qules-cpp.zip"
cmake -S bindings/tests -B "$work/build" -DCMAKE_BUILD_TYPE=Release \
    -DQULES_PACKAGE="$work/qules-cpp.zip" \
    -DQULES_BUNDLE_DIR="$work/definition-wheel/pyqules/_bundle"
cmake --build "$work/build"

# A C++ program has loaded the system's libstdc++ before it loads the library,
# and Julia needs GLIBCXX_3.4.30 (GCC 12). Where the system's is older, preload
# the bundle's for the C++ programs, as bindings/cpp/README.md tells users to.
preload=
if [[ "$(uname -s)" == Linux ]]; then
    system=$(ldd "$work/build/test_cpp" | awk '$1 == "libstdc++.so.6" { print $3 }')
    if ! grep -q 'GLIBCXX_3\.4\.30' "$system"; then
        preload=1
        echo "preloading the bundle's libstdc++ for C++: $system predates GLIBCXX_3.4.30"
    fi
fi

# run_cpp BUNDLE PROGRAM [ARG...]
run_cpp() {
    local bundle=$1
    shift
    if [[ $preload ]]; then
        LD_PRELOAD=$(echo "$bundle"/lib/julia/libstdc++.so.6.*) "$@"
    else
        "$@"
    fi
}

"$work/build/test_c$exe" "$work/test_c-wheel/pyqules/_bundle"
run_cpp "$work/test_cpp-wheel/pyqules/_bundle" \
    "$work/build/test_cpp$exe" "$work/test_cpp-wheel/pyqules/_bundle" "$work/build/stub-bundle"
"$work/build/definition_c$exe"
run_cpp "$work/definition-wheel/pyqules/_bundle" "$work/build/definition_cpp$exe"

# The stress tests take far longer than the rest, so they run at the same time.
# Both logs are printed once both have finished, then a failure of either counts.
"$work/build/test_stress_c$exe" "$work/test_c-wheel/pyqules/_bundle" \
    > "$work/test_stress_c.log" 2>&1 &
stress_c=$!
run_cpp "$work/test_cpp-wheel/pyqules/_bundle" \
    "$work/build/test_stress_cpp$exe" "$work/test_cpp-wheel/pyqules/_bundle" \
    > "$work/test_stress_cpp.log" 2>&1 &
stress_cpp=$!
status=0
wait "$stress_c" || status=1
wait "$stress_cpp" || status=1
for name in test_stress_c test_stress_cpp; do
    echo "== $name"
    cat "$work/$name.log"
done
exit "$status"
