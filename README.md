# Opti++
## Introduction
Opti++ is a framework optimization library fully written in C++. Current version 0.1.0.0 is a preliminary release.  
Currently there are working methodologies available out-of-the-box: DOE Full Factorial, DOE Latin Hypercube, and NSGA-II (real-coded), with a common `Algorithm` base class (`Explorer`, `Optimizer`/`Nsga2`, `RobustDesignAlgorithm`). Each algorithm has its own validated parameter set derived from `TechniqueParameters`.  
Optional parallel evaluation uses a thread pool (`-DOPTIPP_WITH_THREADPOOL=ON`, requires C++23 and TK4CPP). Optional distributed evaluation without network uses worker processes (`-DOPTIPP_WITH_PROCESSPOOL=ON`, requires TK4CPP Process): `ProcessPoolExecutor` is installed with `Algorithm::setExecutor()`, and the worker program calls `runWorkerIfRequested()` at the start of `main`. Exchange format: JSON job and result files (see `include/DistributedExecution.h`). Current status, verification results and the roadmap are in [doc/status/README.md](doc/status/README.md) and [doc/status/TODO.md](doc/status/TODO.md).  
Working examples are available in folder /test.    
Both code and documentation improvments are planned in short time. Documentation is available at this <a href="https://claudeto80.github.io/Opti_plus_plus/docs/html/index.html" target="_blank"> page </a>. A more generic project's overview is available <a href="https://myprogrammingexperiencecom.wordpress.com/opensource-projects/" target="_blank"> here </a>.<br>
Please, share any feedback, requirements and issue at myprogrammingexperience@gmail.com
## Compilation
Currently only source code is released. To create project to be compiled it is possible using CMAake 3.10.0 or later.
Project creation and compilation was tested on MSWindows only with Visual Studio 2017 and MingW64 8.1.0 Maybe that compilation 
can work on other operative sistems and with other compilers. However it is required a C++ compiler which supports at least C++23 standard (the library is built as C++23)

Build options: `OPTIPP_WITH_THREADPOOL`, `OPTIPP_WITH_PROCESSPOOL`, `OPTIPP_ORACLE_TESTS` (all default OFF). The process pool was verified only on Linux with GCC 13.3; it does not build with Clang 18 + libstdc++ 13 (no `std::expected`).

Third-party references live in `3rdParty/` as git submodules. Clone with `git clone --recurse-submodules`, or run `git submodule update --init` afterwards. `3rdParty/NSGA-II-cpp` is used only as a test oracle (`-DOPTIPP_ORACLE_TESTS=ON`, needs GCC 14+ or Clang 18+ with libc++).
