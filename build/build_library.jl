# Builds the native library bundle for the host platform (Windows, Linux or
# macOS). Run from the repository root:
#   julia --startup-file=no --project=build build/build_library.jl [output_directory]
# Output (default build/libqules): bin/qules.dll on Windows, lib/libqules.so on
# Linux or lib/libqules.dylib on macOS, plus the runtime it needs and
# include/qules.h. Distribute the whole directory.
using Pkg
using TOML

VERSION >= v"1.10" || error("The library build requires Julia 1.10 or newer.")
Sys.iswindows() || Sys.islinux() || Sys.isapple() ||
    error("Unsupported platform: build on Windows, Linux or macOS.")
length(ARGS) <= 1 || error("Usage: build_library.jl [output_directory]")

const BUILD_DIR = @__DIR__
const PACKAGE_DIR = dirname(BUILD_DIR)
const OUTPUT_DIR = isempty(ARGS) ? joinpath(BUILD_DIR, "libqules") : abspath(only(ARGS))
const LIBRARY = Sys.iswindows() ? joinpath(OUTPUT_DIR, "bin", "qules.dll") :
                joinpath(OUTPUT_DIR, "lib", Sys.isapple() ? "libqules.dylib" : "libqules.so")

# Never delete or overwrite an existing bundle, even after an interrupted build.
ispath(OUTPUT_DIR) && error("Output already exists: $OUTPUT_DIR. Choose a fresh output directory.")

# ---------------------------------------------------------------------------
# Build environment: the runtime manifest plus PackageCompiler, so building
# never upgrades the pinned JuMP/Ipopt versions. The root project is untouched.
const RUNTIME_MANIFEST = joinpath(PACKAGE_DIR, "Manifest.toml")
const BUILD_MANIFEST = joinpath(BUILD_DIR, "Manifest.toml")
isfile(RUNTIME_MANIFEST) || error("Instantiate the root QULES project before building.")
if !isfile(BUILD_MANIFEST)
    manifest = TOML.parsefile(RUNTIME_MANIFEST)
    for entries in values(manifest["deps"]), entry in entries
        if haskey(entry, "path")
            entry["path"] = abspath(joinpath(PACKAGE_DIR, entry["path"]))
        end
    end
    open(BUILD_MANIFEST, "w") do io
        TOML.print(io, manifest; sorted=true)
    end
end

Pkg.activate(BUILD_DIR)
Pkg.develop(Pkg.PackageSpec(path=PACKAGE_DIR); preserve=Pkg.PRESERVE_ALL)
Pkg.instantiate()

using PackageCompiler  # only in this build process

# ---------------------------------------------------------------------------
# Compile. With --strip-ir, the native bundle cannot JIT missing code paths.
# Exercise the native entry points with a separate build-only workload.
# Compile the source package, not the PackageCompiler build environment.
const WORKLOAD_FILE = joinpath(BUILD_DIR, "precompile_library.jl")
# qules_init.c keeps Windows paths in UTF-16; elsewhere PackageCompiler's default works.
const INIT_FILE = Sys.iswindows() ? (; julia_init_c_file=joinpath(BUILD_DIR, "qules_init.c")) : (;)

PackageCompiler.create_library(
    PACKAGE_DIR,
    OUTPUT_DIR;
    lib_name="qules",
    precompile_execution_file=WORKLOAD_FILE,
    header_files=[joinpath(BUILD_DIR, "qules.h")],
    INIT_FILE...,
    incremental=false,
    filter_stdlibs=true,
    include_transitive_dependencies=true,
    include_lazy_artifacts=false,
    cpu_target="generic",
    sysimage_build_args=`--strip-metadata --strip-ir`,
    force=false,
)
rm(joinpath(BUILD_DIR, "qules_init.o"); force=true)  # PackageCompiler leaves it beside the source

# PackageCompiler's macOS rpaths are relative to the host executable, so a
# host such as Python cannot find libjulia. Search beside the library instead,
# then restore the ad-hoc signature that install_name_tool invalidates.
if Sys.isapple()
    load_commands = read(`otool -l $LIBRARY`, String)
    for rpath in ("@loader_path", "@loader_path/julia")
        occursin("path $rpath ", load_commands) ||
            run(`install_name_tool -add_rpath $rpath $LIBRARY`)
    end
    run(`codesign --force --sign - $LIBRARY`)
end

# ---------------------------------------------------------------------------
# Trim. Everything removed here was verified unused by running the C, C++,
# Python and MATLAB test programs against the trimmed bundle.
const ARTIFACTS_DIR = joinpath(OUTPUT_DIR, "share", "julia", "artifacts")

function remove_file(path)
    islink(path) || chmod(path, 0o777)  # artifacts are installed read-only
    rm(path)
end

# Julia compiler: unusable without IR.
if Sys.iswindows()
    # Also Base libraries QULES never loads: 16/32-bit PCRE, GMP C++ bindings,
    # and unversioned duplicates of libgmp/libmpfr.
    for name in ("libjulia-codegen.dll", "libLLVM-18jl.dll",
                 "libpcre2-16.dll", "libpcre2-16-0.dll", "libpcre2-32.dll", "libpcre2-32-0.dll",
                 "libpcre2-posix-3.dll", "libgmpxx.dll", "libgmpxx-4.dll",
                 "libgmp.dll", "libmpfr.dll")
        path = joinpath(OUTPUT_DIR, "bin", name)
        name in ("libgmpxx.dll", "libgmp.dll", "libmpfr.dll") && !ispath(path) && continue
        remove_file(path)
    end
else
    for (root, _, files) in walkdir(joinpath(OUTPUT_DIR, "lib")), file in files
        if startswith(file, "libjulia-codegen") || startswith(file, "libLLVM")
            remove_file(joinpath(root, file))
        end
    end
end

# Build-time material shipped inside artifacts: static/import libraries,
# headers, docs, man pages and command-line tools (bzip2, xmllint, lstopo, ...).
const BUILD_ONLY_EXTENSIONS = (".a", ".h", ".pdf", ".exe", ".pc", ".cmake", ".la")
const BUILD_ONLY_DIRS = ("include", "doc", "man")
for (root, _, files) in walkdir(ARTIFACTS_DIR), file in files
    path = joinpath(root, file)
    parts = splitpath(relpath(path, ARTIFACTS_DIR))
    in_bin = length(parts) >= 2 && parts[2] == "bin"
    is_tool = in_bin && !endswith(lowercase(file), ".dll")
    if is_tool || any(ext -> endswith(lowercase(file), ext), BUILD_ONLY_EXTENSIONS) ||
       any(in(BUILD_ONLY_DIRS), parts[2:end-1])
        remove_file(path)
    end
end

# Native debug sections: large, never needed at run time. Skipped on macOS,
# where stripping would invalidate the ad-hoc code signatures.
is_shared_library(file) = Sys.iswindows() ? endswith(lowercase(file), ".dll") :
                          occursin(r"\.so(\.\d+)*$", file)
strip_tool = Sys.isapple() ? nothing : Sys.which("strip")
if strip_tool === nothing
    Sys.isapple() || @warn "strip not found; debug sections kept (bundle is larger)"
else
    for (root, _, files) in walkdir(OUTPUT_DIR), file in files
        path = joinpath(root, file)
        is_shared_library(file) && !islink(path) || continue
        chmod(path, 0o755)
        run(`$strip_tool --strip-debug $path`)
    end
end

total = sum(filesize(joinpath(root, f)) for (root, _, files) in walkdir(OUTPUT_DIR) for f in files)
println("QULES library bundle: ", OUTPUT_DIR)
println("Native library: ", LIBRARY)
println("Bundle size: ", round(total / 2^20; digits=1), " MiB")
