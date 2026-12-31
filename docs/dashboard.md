# Dashboard

A local web page with your GitHub projects, their CI runs, and the time FastCi saved in each run.

```bash
python tools/dashboard/dashboard.py
```

Then open <http://127.0.0.1:8787>. Use `--port N` if the port is taken.

You need Python 3.9 or later and [GitHub CLI](https://cli.github.com) 2.81 or later, signed in with `gh auth login`. There is nothing to install.

- **Projects** are the repositories the account owns, collaborates on, or reaches through an organization.
- **Accounts** are the github.com accounts stored in `gh`. To add one, run `gh auth login` again and refresh. Switching in the dashboard does not change the account your terminal uses.
- **CI runs** come from GitHub Actions. Click one to see what FastCi saved.

## Where the numbers come from

The dashboard reads the job logs. GitHub deletes them after the retention period of the repository (90 days by default). It looks for two lines that FastCi prints:

| Line in the log | What it gives | Time saved |
| --- | --- | --- |
| Last line of `fastci run` | Steps executed, reused, failed and skipped | The duration recorded when each reused step last ran. Restoring it is not subtracted. |
| `fastci stats --json`, first and last in the job | Compiler cache hits, misses and uncacheable calls | New hits × average compile time of a miss in that cache, minus the time spent on those hits |

Both are **estimates**, and the dashboard labels them so. They add up compute time over parallel jobs and compilers, so the run gets shorter by less than the total. Restoring and saving the cache with `actions/cache` is not counted.

If a log has no such line, the dashboard says there is no data. It never fills in a number.

### Publish compiler cache savings

The cache statistics are restored together with the cache, so one reading covers many runs. Two readings are needed, one before and one after the build:

```yaml
- uses: seregonwar/FastCi@v0.5.0
  with:
    enable-cmake-launcher: 'true'
- run: fastci stats --json
- run: cmake -S . -B build -G Ninja && cmake --build build
- run: fastci stats --json
  if: always()
```

Action versions after v0.5.0 take the first reading themselves, so only the last step is needed.

## Security

- The server listens on `127.0.0.1` only and refuses requests from other sites. It only reads from GitHub.
- Tokens stay in `gh`. The server asks for one per request and hands it to `gh` through its environment. It never writes, prints or sends one to the page.
- While it runs, any program on the same computer can open the dashboard and see what your accounts can see. Do not run it on a machine you share.
- The page loads its fonts from Google Fonts. Nothing else is requested from other sites.
