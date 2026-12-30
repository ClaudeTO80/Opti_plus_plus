# Opti++
## Introduction
Opti++ is an optimisation and design-exploration framework written in C++23. Current version 0.1.0.0 is a preliminary release.

Every technique is an `Algorithm`: it takes a `Problem` (decision variables with bounds, objective directions, constraints and an evaluation function) and returns a `Result` (decision vectors, objective values, constraint violations and the Pareto front). The available techniques are:

- **Explorers** (sampling plans): Full Factorial and Latin Hypercube (`Explorer`).
- **Design strategies** (`DesignStrategy`, coded units in [-1, 1]): two-level fractional factorial, three-level fractional factorial 3^(k-p) (`ThreeLevelFractionalFactorial`), face-centred CCF, central composite design with a rotatable or orthogonal axial distance (`CentralComposite`), Box-Behnken, Plackett-Burman, definitive screening (Paley I only), maximin Latin hypercube, and D- and I-optimal designs (`OptimalDesign`).
- **Response surface analysis** (`DesignAnalysis`): OLS by Householder QR, coefficient standard errors, two-sided p-values (t test), lack of fit with replicates and ANOVA. For a second-order fit, `stationaryPoint()` returns the stationary point, its nature (minimum, maximum, saddle) and the canonical form; for a first-order fit, `steepestPath()` returns the path of steepest ascent or descent.
- **Optimisers**: NSGA-II for real-coded variables (`Nsga2`), binary-coded NSGA-II with bit-flip mutation only (`Nsga2Binary`), AMGA (`Amga`), VAIS (`Vais`), and opt-aiNet for single-objective multimodal problems (`OptAiNet`).
- **Combinatorial optimisation**: Ant System and Ant Colony System (`AntColony`, `ConstructiveProblem`).
- **Robust design** (`RobustDesignAlgorithm`).
- **Stochastic Design Improvement** (`Sdi`): target-seeking search with a cloud of normal perturbations and the 1/5 rule on the step. Options `adaptStep` (1/5 rule on or off, as in the SDI paper), verification around a point with `verify()`, failure count with `failedEvaluations()`, and a target estimate from the screening with `targetQuantiles()`. Sensitivity maps: Spearman (`Sdi::spearmanMap`) and partial rank correlation (`Sdi::prccMap`), both computed from the screening sample. Screening design (`SdiParameters::screening`): plain Latin hypercube by default, or decorrelated with `ulhs()` or Iman-Conover towards a target correlation matrix (`imanConover()`, `CorrelatedSampling.h`). Uses the header-only Numina statistics and small dense linear algebra. The Doxygen page of `Sdi` gives the distance and ordering formulas, the 1/5 rule, the sample-size formula of the SDI paper, the PRCC formula, and the references with links (Allen 2006, Iman and Helton 1985, Iman, Shortencarier and Johnson 1985, Helton et al. 2006, Saltelli et al. 2000).

## Quick start
A single entry point, `optimize()`, runs any algorithm on a problem:

```cpp
#include "Optimize.h"
#include "Optimizer.h"

using namespace AnalysisGenerator;

Problem problem(bounds, { Sense::Minimize, Sense::Minimize }, 0, evaluate);

Nsga2 nsga2;
nsga2.options.populationSize = 100;
nsga2.options.generations = 200;
Result result = optimize(problem, nsga2);
// result.pareto holds the indices of the non-dominated feasible points.
```

`optimize()` also accepts an executor (`BatchExecutor`) that evaluates the batches, for example in worker processes with `ProcessPoolExecutor`. The examples in [examples/](examples) show a complete program for each of the two usage patterns (`nsga2_zdt1.cpp`, `explorer_latin_hypercube.cpp`), `external_simulator.cpp`).

### External programs as objectives

When the objective is computed by a program that reads and writes files (a solver, a simulator), `makeExternalFunction()` in `External.h` turns its description into the objective function of a `Problem` (build with `OPTIPP_WITH_EXTERNAL=ON`). For each sample it creates a private directory and writes the input from a template in which `{{x0}}`, `{{x1}}`, ... are replaced by the variables. It can also copy existing host files into that directory with the same replacement (`copiedFiles`). The program runs without a shell and with a timeout. The objectives and constraints are read from the output file, in key/value, CSV or JSON format. A failed run marks the sample as failed, and `Retention` decides which directories are kept. [examples/external_simulator.cpp](examples/external_simulator.cpp) shows the whole loop, using the same executable as driver and as simulator.

## Compilation
The project is built with CMake 3.10 or later and requires a compiler with C++23 support. The CI builds it with GCC 13 and with Clang 20 on libstdc++ 14. Verified locally: GCC 13.3, Debug, serial build, 28 of 28 tests passing. Clang 18 on libstdc++ 13 does not build, because `std::expected` is missing and the Sobol design of TK4CPP::Sampling needs it. Windows and MSVC are not verified yet.

Build options (all default OFF unless noted):

| Option | Effect |
| --- | --- |
| `OPTIPP_WITH_THREADPOOL` | Parallel evaluation of the batches with a thread pool (TK4CPP::Thread). |
| `OPTIPP_WITH_PROCESSPOOL` | Distributed evaluation without network, with worker processes (TK4CPP::Process). |
| `OPTIPP_WITH_EXTERNAL` | Objective functions that run an external program per sample (library `OptiExternal`). |
| `OPTIPP_WITH_PERSISTENCE` | Saves and resumes samples and Pareto fronts (library `OptiPersistence`). |
| `OPTIPP_ORACLE_TESTS` | Builds the NSGA-II-cpp oracle test; needs GCC 14+ or Clang 18+ with libc++. |
| `OPTIPP_BUILD_EXAMPLES` | Builds the programs in `examples/` (default ON). |
| `OPTIPP_BUILD_DOCS` | Adds the `optipp_docs` target, which generates the Doxygen reference (needs Doxygen). |

Third-party code lives in `3rdParty/` as git submodules: TK4CPP, NSGA-II-cpp and Numina (`3rdParty/Numina`, header-only, needed by `Sdi`; `OPTIPP_NUMINA_DIR` points to another checkout). Clone with `git clone --recurse-submodules`, or run `git submodule update --init` afterwards. CMake always reads `3rdParty/TK4CPP`, so the submodule is needed for every build, not only for the thread pool and the process pool: without it the configuration stops with "does not contain a CMakeLists.txt file".

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build
(cd build && ctest)
```

## Documentation
The API reference is generated by Doxygen from the headers in `include/` and from the pages in `doc/dox/`. The configuration is `doc/Doxyfile`; output goes to `docs/`.

```sh
cd doc
doxygen Doxyfile
```

Or, after configuring with `-DOPTIPP_BUILD_DOCS=ON`, run `cmake --build build --target optipp_docs`. The configuration documents only the public interface (`EXTRACT_ALL = NO`) and warns about undocumented symbols. Verified with Doxygen 1.9.8: zero warnings. The implementation files in `src/` also carry Doxygen comments, but `src/` is not in the Doxygen input, so those comments do not appear in the generated HTML. The optional features (`OPTIPP_WITH_*`) are predefined, so their classes are documented too. Graphs require Graphviz `dot` on the `PATH`. A hosted copy is available [here](https://claudeto80.github.io/Opti_plus_plus/docs/html/index.html).

## Status and roadmap
Verification results and the open items are in [doc/status/README.md](doc/status/README.md) and [doc/status/TODO.md](doc/status/TODO.md).

## Contact
Share any feedback, requirement or issue at myprogrammingexperience@gmail.com. A more general project overview is available [here](https://myprogrammingexperiencecom.wordpress.com/opensource-projects/).
