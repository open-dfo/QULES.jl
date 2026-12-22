"""Write qules-cpp.zip, the CMake package for C and C++, with the SHA-256 of
each bundle archive in its qules_bundles.cmake.

Usage: python cpp_write_package.py VERSION OUTPUT.zip [qules-bundle-<platform>.zip...]
"""
import hashlib
import sys
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

PLATFORMS = ["windows-x86_64", "linux-x86_64", "linux-aarch64", "macos-x86_64",
             "macos-arm64"]
ROOT = Path(__file__).resolve().parents[2]
FILES = [
    "CMakeLists.txt",
    "c/include/qules_client.h",
    "c/src/qules_client.c",
    "cpp/include/qules/qules.hpp",
]

version, output, *archives = sys.argv[1:]
digests = dict.fromkeys(PLATFORMS, "")
for archive in map(Path, archives):
    platform = archive.stem.removeprefix("qules-bundle-")
    assert platform in digests, archive
    digests[platform] = hashlib.sha256(archive.read_bytes()).hexdigest()

lines = ["# Release version and SHA-256 of each platform's bundle archive.",
         f'set(QULES_VERSION "{version}")']
lines += [f'set(QULES_SHA256_{p.replace("-", "_")} "{d}")' for p, d in digests.items()]

with ZipFile(output, "w", ZIP_DEFLATED) as package:
    for name in FILES:
        package.write(ROOT / "bindings" / name, name)
    package.write(ROOT / "LICENSE", "LICENSE")
    package.writestr("qules_bundles.cmake", "\n".join(lines) + "\n")
