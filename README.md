# QULES.jl

QULES is a Julia solver for unconstrained derivative-free optimization.
It minimizes black-box objective functions using diagonal quadratic envelopes
within a trust-region framework.

## Installation

Requires Julia 1.10 or later.

```julia
using Pkg
Pkg.add(url="https://github.com/open-dfo/QULES.jl")
```

## Usage

```julia
using QULES

f(x) = (x[1] - 1.0)^2 + 10.0 * (x[2] + 2.0)^2

result = optimize_qules(
    f, [3.0, 1.0];
    max_evals = 150,
    Delta0 = 1.0,
    verbose = false,
)

@show result.x_best result.f_best result.evals
```

### Options

Pass these options as keywords to `optimize_qules`:

| Parameter | Default | Meaning |
| --- | --- | --- |
| `max_evals` | `300` | Objective evaluation budget |
| `Delta0` | `1.0` | Initial trust-region radius |
| `Delta_min` | `1e-8` | Stop when the radius reaches this value |
| `Delta_max` | `100.0` | Largest trust-region radius |
| `rotation` | `true` | Learn the envelope orientation; `false` keeps coordinate axes |
| `verbose` | `true` | Print iteration output |
| `inner_optimizer` | `nothing` | JuMP optimizer for the inner problem; `nothing` uses Ipopt |

The remaining algorithm parameters and their defaults are listed in
`QULESConfig` (`src/types.jl`).

## Rotation

By default, `rotation=true` learns the envelope orientation from existing
objective evaluations using pairwise Jacobi updates. The orientation update
makes no additional objective calls. Set `rotation=false` to keep
coordinate-aligned axes. `result.Q_frame` contains the frame axes as columns.

```julia
f_rotated(x) = (x[1] + x[2])^2 + 10.0 * (x[1] - x[2])^2

result = optimize_qules(
    f_rotated, [3.0, 1.0];
    max_evals = 150,
    rotation = true,
    verbose = false,
)

@show result.x_best result.f_best result.Q_frame
```

## Inner optimizer settings

Ipopt is the default inner optimizer. Pass `inner_optimizer=KNITRO.Optimizer`
to use Knitro with its default options. To supply custom settings, use JuMP's
`optimizer_with_attributes`:

```julia
using QULES, JuMP, KNITRO

knitro = optimizer_with_attributes(
    KNITRO.Optimizer,
    "outlev" => 0,
    "maxit" => 1000,
    "feastol" => 1e-8,
)

result = optimize_qules(
    f, [3.0, 1.0];
    inner_optimizer = knitro,
    max_evals = 150,
    verbose = false,
)
```

## Python

```sh
pip install pyqules
```

Runs on Windows, Linux and macOS without a Julia installation. Usage examples,
options and requirements: [`bindings/python`](bindings/python).

## MATLAB

In MATLAB R2025a or later: Home → Add-Ons → Get Add-Ons, search for
**QULES** and click **Add**
([File Exchange](https://www.mathworks.com/matlabcentral/fileexchange/185309-qules)).

Runs on Windows, Linux and macOS without a Julia installation. Usage examples,
options and requirements: [`bindings/matlab`](bindings/matlab).

## C and C++

With CMake 3.21 or later:

```cmake
include(FetchContent)
FetchContent_Declare(qules
    URL https://github.com/open-dfo/QULES.jl/releases/download/0.1.8/qules-cpp.zip
    TLS_VERIFY TRUE)
FetchContent_MakeAvailable(qules)
target_link_libraries(my_program PRIVATE qules::cpp)   # or qules::c
```

Runs on Windows x64, Linux (x86-64 and ARM64) and macOS without a Julia
installation; older Linux distributions need one extra step for C++. Usage
examples, options and requirements: [`bindings/c`](bindings/c) and
[`bindings/cpp`](bindings/cpp).

## Citation

If you use QULES in your work, please cite:

```bibtex
@misc{demirci2026qules,
      title={Quadratic Envelope Search for Evaluation-Efficient Derivative-Free Optimization},
      author={Fatih Demirci and Lorenzo Sabug Jr. and Urban Fasel and Eric C. Kerrigan},
      year={2026},
      eprint={2611.38216},
      archivePrefix={arXiv},
      primaryClass={math.OC},
      url={https://arxiv.org/abs/2611.38216},
}
```
