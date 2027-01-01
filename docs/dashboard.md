# Dashboard

A native desktop application (Rust + GPUI) that shows your GitHub projects, their
Actions runs, the time FastCi saved in each run, and a secure Fleet view for
pairing remote build workers on a private network.

## Download

Prebuilt `fastci-dashboard` archives are attached to
[GitHub releases](https://github.com/seregonwar/FastCi/releases/latest):

- Windows x64: `fastci-dashboard-windows-x86_64.zip`
- macOS Apple Silicon: `fastci-dashboard-macos-arm64.tar.gz`
- Linux x86_64: `fastci-dashboard-linux-x86_64.tar.gz`

Checksums are in `fastci-dashboard-SHA256SUMS.txt` and each archive has a
GitHub build-provenance attestation (`gh attestation verify <asset> --repo
seregonwar/FastCi`). You still need the GitHub CLI (`gh` 2.81+) signed in with
`gh auth login`. See also the download page on
[fastci.dev/download.html](https://fastci.dev/download.html).

## Build and run

You need [Rust](https://rustup.rs) (stable) and [GitHub CLI](https://cli.github.com)
2.81 or later, signed in with `gh auth login`.

```bash
cargo run --release --manifest-path tools/dashboard/Cargo.toml
```

On Debian/Ubuntu the GPUI build also needs the usual desktop development
packages:

```bash
sudo apt-get install build-essential pkg-config libfontconfig-dev \
  libfreetype-dev libwayland-dev libxkbcommon-dev libxkbcommon-x11-dev \
  libxcb1-dev libx11-dev libx11-xcb-dev libvulkan1
```

- **Projects** are the repositories the selected account owns, collaborates on,
  or reaches through an organization.
- **Accounts** are the github.com accounts stored in `gh`. To add one, run
  `gh auth login` again and refresh. Switching in the dashboard does not change
  the account your terminal uses.
- **CI runs** come from GitHub Actions. Select one to see what FastCi saved.
  Press `Ctrl+1` for Runs, `Ctrl+2` for the pipeline Graph and `Ctrl+3` for
  Workers.

### Local clones

The dashboard does not write a separate repository cache to disk. Instead it
looks for existing git clones in common workspace folders (`~/source/repos`,
`~/repos`, `~/projects`, `~/code`, `~/src`, `~/dev`, `~/Developer`,
`~/Documents/GitHub`, `~/GitHub`) or in the path-separator-separated
`FASTCI_REPO_DIRS` environment variable.

Discovered clones whose `origin` points to `github.com` populate the project
list immediately while the full GitHub list refreshes in the background, and
add local context without opening GitHub:

- current branch (or `detached`) and `*` when the working tree has changes
- ahead/behind counts versus the upstream branch
- latest commit short hash, summary and age
- whether a `fastci.json` pipeline is present
- the local path and an **Open folder** action

Already-fetched repository lists are cached in memory for the session so
switching back to an account is instant; nothing is duplicated on disk. The
local `git` command is used only to read status/log data and failures fall back
to the filesystem data (branch, remote, config).

## Pipeline graph

The **Graph** tab renders the selected local clone's `fastci.json` as an
interactive build DAG, similar to the FastCi website demo but using real
project data:

- Jobs expand matrix definitions and appear as nodes coloured by cache policy
  (teal: cacheable, orange: runs every time, red: missing source input).
- Source files and artifacts are file nodes with edges from inputs to jobs,
  jobs to outputs and `needs` dependencies. Implicit producer/consumer links
  through matching output/input paths are drawn without duplicating an explicit
  `needs` edge.
- Local file presence is checked on disk: missing source inputs are warnings,
  while unbuilt artifacts are shown as `not built`.
- Click a node to highlight its direct dependencies/dependents (others dim)
  and open the inspector with command, cache setting, inputs, outputs, matrix
  values, resources, timeout, retries and connected nodes. `Esc` clears the
  selection.
- Shows project summary chips (jobs, cacheable/always-run counts, files,
  missing inputs, cache dir, verify mode), the local path/branch and buttons to
  reload the manifest or open the clone folder.
- Large manifests are bounded to the first 160 jobs and 256 files with a
  visible notice. Projects without a local clone or without `fastci.json` get
  a short guide instead of an empty canvas.

When a local clone has no `fastci.json`, the Graph view offers **Add FastCi**.
It runs the existing FastCi CLI (`fastci init`) in the clone root, shows
progress/errors inline (with retry), validates that the generated manifest
parses, reloads the graph and displays the CLI report as a dismissible notice
keyed to that project. The CLI is resolved from `FASTCI_BIN`, next to the
dashboard executable, `%LOCALAPPDATA%\FastCi\bin`, `~/.local/bin`,
`build-native/` or `PATH`. The subprocess has a 300-second default timeout
(configurable with `FASTCI_INIT_TIMEOUT_SECS`, clamped to 5–3600), kills the
whole process tree on timeout, caps captured stdout/stderr at 256 KiB, and
never overwrites an existing manifest. Generated manifests declare refined
inputs and outputs: Linux kernel trees get an out-of-tree
`linux-kernel-build` job, C/C++ and multi-language projects hash source globs
plus lock/toolchain/config files with build directories excluded, and
Maven/Gradle/.NET/Swift declare artifact directories; steps without safe
output declarations remain log-only or uncacheable.

## CI runs cache and live updates

- The first page of runs and every opened run detail (including parsed job
  logs) are cached in memory for the session, so revisiting a project or run
  is instant. Nothing is written to disk.
- Cached runs lists older than 30 seconds refresh silently in the background;
  completed run details are reused until an explicit **Refresh** (or F5),
  which clears the CI caches and fetches fresh data.
- In-progress runs and jobs refresh automatically every 12 seconds without a
  loading screen, and a failed background refresh keeps the last good data
  visible.

## Where the numbers come from

The dashboard reads the job logs. GitHub deletes them after the retention
period of the repository (90 days by default). It looks for two lines that
FastCi prints:

| Line in the log | What it gives | Time saved |
| --- | --- | --- |
| Last line of `fastci run` | Steps executed, reused, failed and skipped | The duration recorded when each reused step last ran. Restoring it is not subtracted. |
| `fastci stats --json`, first and last in the job | Compiler cache hits, misses and uncacheable calls | New hits x average compile time of a miss in that cache, minus the time spent on those hits |

Both are **estimates**, and the dashboard labels them so. They add up compute
time over parallel jobs and compilers, so the run gets shorter by less than the
total. Restoring and saving the cache with `actions/cache` is not counted.

If a log has no such line, the dashboard says there is no data. It never fills
in a number.

### Publish compiler cache savings

The cache statistics are restored together with the cache, so one reading
covers many runs. The FastCi action prints `fastci stats --json` before the
build; add the trailing reading after the build so the dashboard can compare
the two:

```yaml
- uses: seregonwar/FastCi@v0.6.0
  with:
    enable-cmake-launcher: 'true'
- run: cmake -S . -B build -G Ninja && cmake --build build
- run: fastci stats --json
  if: always()
```

## Secure remote workers (Fleet)

The **Fleet** view turns the dashboard into a controller for remote machines,
for example a Mac compile worker or a separate release-publishing machine on
the same private LAN or VPN.

1. Open the **Fleet** tab and press **Start worker server**. The server listens
   on `0.0.0.0:8788` (override with `FASTCI_DASHBOARD_PORT`) and keeps its
   static controller key in the dashboard config directory
   (`worker-server.key`).
2. Copy the displayed pairing command to the other machine and run it there:

   ```bash
   fastci-dashboard worker --connect HOST:PORT --code CODE --pin FINGERPRINT \
     --name my-compile-worker --roles compile
   ```

   Build the same `fastci-dashboard` binary on the worker machine (or copy it
   over). Workers connect outbound, so no inbound port needs to be opened on
   them. `--roles publish` (or `--roles compile,publish`) grants release rights;
   prefer a separate Publish worker on a trusted machine.
3. The worker appears in the Workers list with its roles, capabilities, labels,
   heartbeat and current job. Use **Dispatch a job** to select a role, an auto
   or explicit target worker, a program, verbatim arguments (never passed
   through a shell) and a timeout. Output streams live into the job inspector
   and can be copied with **Copy log**.

### Security model

- Transport is Noise `XXpsk3_25519_ChaChaPoly_BLAKE2s` (X25519, ChaCha20-Poly1305,
  BLAKE2s) using static keys on both ends and a fresh 128-bit pairing code
  (26 Crockford Base32 characters). Every payload frame is encrypted and
  authenticated.
- Workers should pass `--pin FINGERPRINT` (from the controller card) so they
  refuse to talk to a different server on the LAN. The pin accepts the grouped
  fingerprint or the full public key hex.
- **Rotate code** invalidates the pairing code for new workers; already paired
  workers stay connected. **Stop server** disconnects all workers. To revoke a
  single worker, stop the server or rotate the identity file and restart.
- Jobs run directly without a shell, in a fresh scratch directory per job,
  with a sanitized environment, a timeout, and a bounded output size. A
  worker's role list is enforced by both controller and worker, so a Compile
  worker refuses Publish jobs.
- Pair only on a private network or VPN with machines you trust. Jobs are not
  OS-sandboxed and the worker process runs with the privileges of your user.
  Grandchild processes are not killed on timeout, and a descendant holding the
  output pipes can delay completion.
- The controller does not send GitHub tokens to workers. GitHub access stays
  on the controller, through `gh`, as described below.

## Security of the dashboard

- GitHub tokens stay in `gh`. For each account the dashboard asks
  `gh auth token --user <login>` and passes the token only to the child `gh`
  process through `GH_TOKEN`; ambient `GH_TOKEN`, `GITHUB_TOKEN`, `GH_HOST`,
  `GH_DEBUG` and `GH_ENTERPRISE_TOKEN` are removed so another account can never
  leak into the view. It never writes, prints or displays a token.
- A blank or missing token for an account is an error, never a silent fallback
  to the active account.
- Links are opened only for validated `https://github.com/...` URLs.
- Local clone discovery only reads git metadata inside the configured/default
  workspace roots and runs local `git status`/`git log`; no repository data is
  copied elsewhere and no network request is made for local scanning.
- The UI is local and makes no third-party requests (no web fonts or
  analytics). The only network traffic is through `gh`, public avatar images
  loaded from GitHub when an account is shown (no GitHub token is sent with
  them), and, if you start it, the encrypted worker server.
- Worker identity private keys are generated with OS randomness and stored as
  files with owner-only permissions where the OS supports them.
