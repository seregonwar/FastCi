# cachefuzz: differential correctness test for compiler caches

`cachefuzz.py` checks that a compiler cache never returns a wrong object. It builds
random C include trees from a seed, changes them between builds, and compiles every
step twice: once without a cache (the reference) and once through each cache. Then it
compares the two objects byte for byte.

A **wrong hit** is a cache hit whose object is not the reference object, or a hit
when the reference compile fails. In both cases a real build would link stale code.

## What the scenarios contain

- quoted and angle includes, nested up to 4 levels, over `inc1..inc3` (`-I` / `/I`)
- headers in subfolders that include a header from a parent folder without `-I`:
  through the includer-folder search of MSVC and clang-cl, or as `"../x.h"`
- `#include_next`, computed includes (`#define H "x.h"` / `#include H`, and `-DH=<x.h>`
  on the command line), `__has_include`, and `#embed` where the compiler accepts them
- every header defines an `int` with a unique name and a random value, so any change
  in which file is included, or in its content, changes the object

Mutations between builds: change a header (same size), add a header with the same
name in another folder (shadowing), delete, rename, move, create or delete a
`__has_include` target, change the `#embed` data, `touch`, change a header nobody
includes, and no change. The last three must give a hit.

## Usage

```powershell
python tools/cachefuzz/cachefuzz.py --scenarios 50 --steps 8 --seed 1
```

Options:

- `--compilers msvc,clang-cl,clang,gcc`: missing toolchains are skipped with a message.
  MSVC is found through `vswhere` and `vcvars64.bat`, so no Developer Prompt is needed.
  On Windows, gcc is also looked for in `C:\msys64\ucrt64\bin`.
- `--caches fastci,fastci-pp,ccache,sccache`: `fastci-pp` is FastCi with
  `FASTCI_PP_CACHE=1`. Missing caches are skipped.
- `--fastci PATH`, `--ccache PATH`, `--sccache PATH`, `--gcc PATH`: by default FastCi
  comes from `build/Release/fastci.exe` (or `build/fastci`) and the others from `PATH`.
- `-j N`: scenarios run in parallel. Each scenario has its own cache folders.
- `--json FILE`: full results, including the list of seeds and of findings.

The run ends with a line per compiler, `N scenari, hit sbagliati: ...`, and then a
table per cache:

| column | meaning |
| --- | --- |
| `hits` / `miss` / `uncach` | how the cache reported the call (`uncach`: compiled without the cache, with the reason) |
| `fail` | the compile failed (normally the reference compile failed too) |
| `WRONG-HIT` | hit with a different object, or hit when the reference compile failed |
| `wrong-status` | exit status different from the reference (hit or not) |
| `wrong-obj-miss` | non-hit call whose object differs from the reference |
| `reuse%` | correct hits / steps whose reference object already appeared earlier in the scenario |

The exit code is 1 if there is at least one wrong hit.

## Reproducing a finding

Each finding prints a command such as:

```powershell
python tools/cachefuzz/cachefuzz.py --compilers msvc --caches fastci --scenario-seed 1819850096 --steps 8 --keep -v
```

The same seed always builds the same tree and applies the same mutations. `-v` prints
each step. The scenario folder is kept: `proj/` is the tree after the last step,
`steps.log` holds the per-step results, and `stepN-ref.*` / `stepN-<cache>.*` hold
the two different objects. To stop at the failing step, pass `--steps N`.

## Notes

- Objects must be reproducible. The harness passes `/Brepro` to cl and clang-cl and
  `-mno-incremental-linker-compatible` to the MSVC-target clang driver. It checks this
  with two compiles one second apart, and skips the compiler if they differ.
- sccache uses a single server, so its compiles run one at a time to keep the
  hit/miss counters exact. sccache counts a failed compile neither as a hit nor as a
  miss: the harness reports it under `fail`, like the other caches.
