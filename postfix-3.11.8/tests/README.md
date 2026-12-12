# tests/ — the Postfix test harness

The tree carries ~378 test targets in 16 directories. Most of them predate this
harness and are driven by `Makefile.in` recipes that run a program and compare
its output against a `.ref` file. This directory does not replace them. It adds
one runner, one report format, a quarantine list for breakage that already
existed, and a shared driver for new unit tests.

## Quick start

```sh
make makefiles shared=yes dynamicmaps=no    # the mock-based tests need this
make -j8
make check
```

`shared=yes dynamicmaps=no` is the recommended local configuration because
`src/testing/libtesting.a` works by symbol interposition: under a static build
the mock-based tests cannot link. `make check` runs its own build pre-flight
(`make` and `make update`), so a stale tree is built before anything is tested;
a build failure exits 2 and reports as one build failure.

```sh
make check                          # everything
make check JOBS=8                   # directories in flight (default: 4)
make check TESTS='src/util/*'       # select by glob on dir/target
make check TEST_TIMEOUT=30          # per-target timeout in seconds
```

`make tests` still exists as the old low-level per-directory driver. It stops at
the first failure and has no summary; use `make check`.

The runner itself:

```sh
tests/run --list                    # what would run
tests/run --filter 'src/dns/*'      # run a subset
tests/run -j1                       # serial, for debugging
tests/run --selftest                # check the failure classifier
```

Exit codes: `0` everything passed or is a known issue, `1` a real failure,
`2` harness or build error. Note that `make check` reports a failed run as make
status 2 (make's convention for a failed recipe); the runner's own status is in
the log, and CI gates on non-zero either way.

## Reading the output

TAP goes to stdout, the summary to stderr:

```
SUMMARY: 378 targets, 233 ok, 0 failed, 121 known-broken, 24 skipped, 0 xpass
FAIL src/util/unescape_test: output mismatch (log: tests/results/logs/src/util/unescape_test.log)
```

Each target has a full log under `tests/results/logs/<dir>/<target>.log`.

The runner pins `TZ=EST5EDT` for every target: the golden files that render
queue-file timestamps were produced in that zone, and comparing them against a
developer's local zone makes 59 targets fail for no reason. If you regenerate
those expectations in another zone, set `TEST_TZ` to match.
Failure reasons are classified, and the classes matter:

| reason | meaning |
|---|---|
| `output mismatch` | the test ran; its output differs from the `.ref` |
| `crash (SIGSEGV)` | the test binary died on a signal — a bug, not a golden file |
| `missing dependency or command (exit 127)` | a tool is missing from the machine |
| `timeout after Ns` | killed at the limit; the suite continued |
| `test failed (exit 1)` | the recipe failed without a diff or a crash |

`--junit FILE` writes JUnit XML for CI.

## Adding a test

1. Add the target and its recipe to the directory's `Makefile.in`, and add it to
   that directory's `tests:` prerequisite list.
2. Run `make update-manifest` and commit `tests/manifest.tsv`. The manifest is
   generated from the `tests:` lists; `tests/mkmanifest --check` fails when a
   target exists but is not listed, so a test cannot be silently left out of the
   run.
3. If the target needs something the machine may not have, add a `requires`
   column in `tests/overrides.tsv`:

   | value | probe |
   |---|---|
   | `shared` | built with `shared=yes` (mock interposition) |
   | `network` | only with `--network` (live DNS) |
   | `dict` | `/usr/share/dict/words` exists |
   | `sqlite`, `lmdb`, `cdb` | the map type was built |

   A failing probe reports `# SKIP: requires …`, not a failure.

For a new **unit test** in C, use `ptest` instead of hand-rolling a driver:

```c
#include <ptest.h>

static int case_parses(const PTEST_CASE *tp)
{
    PTEST_INT(1, parse("x"));
    PTEST_STR("x", render());
    return (0);
}

static int case_skips(const PTEST_CASE *tp)
{
    PTEST_SKIP("not on this platform");
    return (0);
}

static const PTEST_CASE test_cases[] = {
    {.label = "parses", .action = case_parses},
    {.label = "skips", .action = case_skips},
    {0},
};

PTEST_MAIN(test_cases);
```

Per-case data goes after the common prefix and is read through the pointer the
action receives:

```c
typedef struct { PTEST_CASE base; const char *in; int want; } MY_CASE;
static int case_x(const PTEST_CASE *tp) {
    const MY_CASE *mp = (const MY_CASE *) tp;
    PTEST_INT(mp->want, f(mp->in));
    return (0);
}
```

Each case runs in a forked child, so a segfault is attributed to its own case
and mock state cannot leak between cases — that is why there is no
`ptest_mocks_reset()`: expectations are armed inside the case that needs them,
and the next case starts from the parent's clean copy. Arm the mock at the top
of each case that needs it. The driver takes `--list` and
`--filter REGEX`. Mark the manifest row `protocol=tap` in
`tests/overrides.tsv` so the runner passes the program's TAP through instead of
wrapping its exit status.

## Quarantine

`tests/known-issues.tsv` lists targets that already fail, with a reason, a
platform (`any`, `darwin`, `linux`) and a build configuration (`any`, `static`,
`shared`). A listed target that fails is reported as `# TODO` and does not fail
the run. A listed target that starts **passing** is reported as `XPASS`, and
`--strict-xpass` makes that fatal, so the list cannot rot.

The rule is: an unlisted failure is a real failure. Do not add a row for
something that worked yesterday, and do not widen a row to a wildcard to hide a
new failure in the same directory. Machine differences belong in `requires`
above, not here.

Regenerate the baseline from the environment that enforces it:

```sh
tests/run --emit-baseline          # rows for the current failures
```

`tests/KNOWN-ISSUES.md` records what each group of rows is and what fixing it
involves.

## Blessing golden files

When you change behaviour on purpose, the golden tests will fail. To rewrite
their expectations deliberately:

```sh
tests/run --bless --filter 'src/postmap/*'
git diff --stat -- '*.ref'
```

`--bless` refuses to run without an explicit selection. It works by putting
`tests/bless/diff` and `tests/bless/cmp` first on `PATH` for that run; the shims
rewrite an expectation only when one operand is a path ending in `.ref`,
atomically, and print `BLESS <path>`. Everything else — including the
`cmp -s lib ../lib/libx` lines in `update:` recipes and comparisons whose
expectation comes from a pipe (`sed … | diff - test68.tmp`) — is left alone, and
the piped ones are reported as `cannot bless` so you edit them by hand. Review
the result with `git diff`, exactly like code.

## Measuring coverage

```sh
make coverage
make coverage JOBS=8 TESTS='src/util/*'
```

This works on a **copy** of the tree (uncommitted changes included), so your
normal build is never reconfigured. It configures the copy with clang's
source-based instrumentation (`CCARGS=-fprofile-instr-generate
-fcoverage-mapping`), builds it, runs the manifest suite there with one profile
per process, merges the profiles, and writes:

| file | content |
|---|---|
| `tests/results/coverage/report.txt` | per-file region/line/branch table |
| `tests/results/coverage/lcov.info` | LCOV, for `genhtml`/`gcovr`/Codecov |
| `tests/results/coverage/summary.txt` | TOTAL line plus how it was produced |

The instrumented build tree is removed afterwards; `--keep` keeps it.

Two honest caveats. It reports the C code the suite **executes**, so the
Makefile recipes that make up most of the targets are not measured, and the
capability-skipped and known-broken targets only contribute the code they reach
before they stop. It is a map of what the suite touches, not a quality score.
The static configuration is used deliberately: under `shared=yes` the code lives
in dylibs, and `makedefs`'s `SHLIB_LD` line carries no instrumentation.

`genhtml tests/results/coverage/lcov.info -o tests/results/coverage/html` for
the browsable version.

## Files

| file | purpose |
|---|---|
| `run` | the runner |
| `mkmanifest` | generates and verifies `manifest.tsv` from the `tests:` rules |
| `manifest.tsv` | generated list of every leaf test target and its handling |
| `overrides.tsv` | hand-maintained `kind`/`protocol`/`lane`/`requires` per target |
| `known-issues.tsv` | measured, dated quarantine list |
| `KNOWN-ISSUES.md` | what the quarantined failures are, and the backlog |
| `bless/diff`, `bless/cmp` | `--bless` shims |
| `coverage` | coverage build + suite + report (see above) |
| `results/` | generated: logs, scratch, JUnit (git-ignored) |
