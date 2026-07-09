# AGENTS.md

## Cursor Cloud specific instructions

UE-Sim is a self-contained **C++ / ns-3 (3.44) network simulator** — there are no long-running services, databases, or daemons. "Running the app" means building the ns-3 tree and running a simulation program. All commands run from the repo root as the non-root `ubuntu` user (this ns-3 refuses to run as root). Standard build/run commands are documented in `README.md`.

### Compiler caveat (important, non-obvious)
The base image's default `c++`/`cc` point to **Clang 18**, which targets a gcc-14 toolchain that is not installed, so linking fails with `cannot find -lstdc++`. This repo builds with **GCC** (README targets GCC 10.1.0+). The `c++`/`cc` alternatives are set to `g++`/`gcc` during environment setup (re-asserted by the update script), so you normally don't need to do anything. If a build ever fails with `-lstdc++` not found, run:
```bash
sudo update-alternatives --set cc /usr/bin/gcc
sudo update-alternatives --set c++ /usr/bin/g++
```

### Missing transitive includes caveat (important, non-obvious)
The custom modules (`src/soft-ue`, `src/sue-sim-module`) rely on transitive standard-library includes (e.g. `std::map`, `std::vector`, `std::queue`) that were implicit on the older GCC the project targeted but are no longer pulled in by GCC 13's libstdc++. Rather than modifying source, the build is configured with `CXXFLAGS` that force-include the needed standard headers. **These flags are already baked into `cmake-cache` (via `CMAKE_CXX_FLAGS`), so incremental `./ns3 build` and `./ns3 run` work with no extra steps.**

If you ever need to **re-run `./ns3 configure`** (e.g. after `./ns3 clean` / `distclean`, or to change options), you MUST re-apply these flags or the custom modules will fail to compile:
```bash
export CXXFLAGS="-include cstdint -include string -include vector -include array -include map -include unordered_map -include set -include unordered_set -include queue -include deque -include list -include memory -include functional -include algorithm -include utility -include tuple -include limits -include cmath -include sstream"
./ns3 configure --enable-examples --enable-tests
./ns3 build
```

### Build / run / test
- Build: `./ns3 build` (full tree, ~15-20 min cold; incremental is fast). Build a single module with `./ns3 build soft-ue`.
- Primary end-to-end run (soft-ue / UEC stack): `./ns3 run uec-e2e-concepts -- --transactionSize=4000 --packetCount=2`
- Second product (sue-sim-module, multi-XPU topology sim): `./ns3 run SUE-Sim` (very verbose stdout; redirect to a file). Uses config under `scratch/SUE-Sim/config/`.
- Runnable scratch programs: `uec-e2e-concepts`, `Soft-UE`, `SUE-Sim`.
- Tests: this `./ns3` wrapper has **no `test` subcommand**. The core `soft-ue` tests are standalone executables built to the repo root: run `./build/ses-manager-test`, `./build/pds-manager-test`, `./build/pds-full-test`. The ns-3 framework test runner is `./build/utils/ns3.44-test-runner-default` (`--list` to list suites); `sue-sim-module` does not register a suite there.
- Lint/style (optional, needs `clang-format`): `python3 utils/check-style-clang-format.py .`

### Optional features (all OFF by default here)
SQLite, GTK3/PyViz visualizer, GSL, Eigen, MPI, Python bindings, NetAnim are optional and not installed. The core simulator does not need them.
