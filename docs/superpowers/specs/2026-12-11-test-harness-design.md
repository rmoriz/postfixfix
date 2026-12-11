# Test harness for Postfix 3.11.8 — design

Date: 2026-12-11
Status: draft for approval

## 1. Intent

`postfixfix` is a git-ified copy of the Postfix 3.11.8 source tree. The reason to
add a test harness is to make patching Postfix safe: when a local change breaks
something, we want to know within a minute, on the developer's machine and in CI,
without reading 16 directories of build output.

The tree already contains a large but unrunnable-as-a-whole test suite. This
design does not replace it and does not fix it. It puts a runner and a reporting
format in front of what exists, quarantines the entries that are already broken
or non-hermetic, adds a blessed way to regenerate expected output, and adds one
place to write new unit tests.

## 2. What exists today (measured, not assumed)

* 51 directories declare a `tests:` target, but only **16 reach a real leaf**;
  35 are no-ops. Total: **377 runnable leaf test targets** — 319 golden, 43
  program, 15 script — plus 3 rows that are build prerequisites, not tests
  (`tests: all …` in `src/util`, `tests: update …` in `src/bounce`).
  Concentration: `src/postconf` 88 (named `test1`…`test92`, not `*_test`),
  `src/util` 72, `src/global` 56.
* Two shapes dominate:
  * **golden** — `./prog < foo.in 2>&1 | diff foo.ref -`, failure = textual diff.
    Comparison is `diff` in 388 places and `cmp` in 26; a minority compare
    through a pipeline (`sed … | diff - test68.tmp`, `… | diff map-x2.ref -`).
  * **program** — 28 dedicated C programs, 24 of them table-driven (~288
    `TEST_CASE` entries), failure = exit status.
* `src/testing/libtesting.a` provides the mock layer (`mock_stat`,
  `mock_open_as`, `mock_spawn_command`, `msg_capture`, `mock_dict`). It works by
  symbol interposition, so it needs `shared=yes dynamicmaps=no`. The audit found
  three *different* reasons a program needs that build: mock interposition (4
  programs), test-local `var_*` globals that would duplicate static-lib symbols
  (10), and neither (12).
* **`make tests` on a clean tree is broken by ordering.** `src/util` and
  `src/smtpd` tests need `../postmap/postmap`, and `src/cleanup` needs
  `../postcat/postcat`, but those directories come later in `$(DIRS)`;
  `libtesting.a`/`nosleep.so` are never built by `make tests` at all. Worse, a
  missing prerequisite can be silently invented by make's built-in `%: %.o`
  rule.
* Top-level `make tests` is `set -e` over the 51 directories: it aborts at the
  first failing target, prints no summary, and has no way to express "known
  broken".
* There is no CI, no `.gitignore`, no report format, no timeout, no filter, and
  no bless path.
* Measured on this machine (macOS 26 / arm64 / Apple clang 21), full `make -i
  tests`: default/static ≈4 min, `shared=yes dynamicmaps=no` ≈2.5 min,
  **138 of 377 targets fail in each configuration** (different sets). Reasons:
  1. locale/UTF-8 golden files written on glibc and compared against BSD libc
     (`fold_addr_test`, `casefold_test`, `strcasecmp_utf8_test`, `unescape_test`,
     `byte_mask_test2`), and 5 targets needing `/usr/share/dict/words`;
  2. non-hermetic: **22 targets need live DNS** (15 in `src/dns`, 6 in `src/smtpd`,
     `src/util/myaddrinfo_test`; the 8 `dnsbl_*` ones query Spamhaus and are the
     flakiest targets in the tree), TLS fixtures (`tls_certkey`, `tls_dane`,
     `tls_dh`, `tls_mgr`), optional DB backends (`dict_sqlite_test`, lmdb/cdb);
  3. genuine defects: segfaults (exit 139) in `mail_addr_find_test`,
     `mail_addr_map_test`, `transport_test`, `smtp_map11_test`, exit 127 in
     `midna_domain_test`, and two known-red unit programs
     (`smtp_reqtls_policy_test` 2/10 cases, `nbdb_surrogate_test` aborts
     silently); `ossl_digest_test` only builds with `USE_TLS`.
* Each target takes 30–150 ms, so the suite is cheap. The cost today is
  diagnosis, not runtime.
* Per-directory recipes use **shared scratch filenames** — `junk` (151 uses,
  from the `mv $@.o junk` trick) and per-test `*.tmp` outputs. No directory is
  parallel-safe.

## 3. Goals

1. One command — `make check` — builds what is stale, runs every test target
   that exists, does not stop early, and exits 0 only if nothing regressed
   against a declared baseline.
2. Every failure is attributable: which directory, which target, why (diff
   mismatch / nonzero status / crash / timeout / missing capability), and where
   to read the full log.
3. Pre-existing breakage is quarantined explicitly and visibly, not hidden: a
   known-broken test that starts passing is reported as such.
4. Machine-readable results (TAP, plus JUnit XML for CI) with a human summary.
5. `--bless` regenerates expected output for golden tests deliberately and
   reviewably, because patching behaviour on purpose is the primary use case.
6. A supported way to write new unit tests — assertions, fixtures, mock
   integration — replacing the copy-pasted drivers, with no new dependencies.
7. CI on every push, on the same pinned images that define the baseline.

## 4. Non-goals

* Fixing the 138 failing targets. Each gets a reason in a quarantine list and an
  entry in a backlog.
* Replacing the generated-Makefile build system or porting tests to another
  framework.
* Making DNS/TLS tests hermetic. They stay opt-in or quarantined.
* Rewriting upstream tests. The runner treats existing targets as opaque
  commands.
* Coverage measurement.

## 5. Anti-goals

* Green because something was silently skipped. Hence a generated manifest that
  CI verifies is complete, an explicit `SKIP` reason per skip, and a summary
  that always prints attempted/skipped/quarantined counts.
* A harness that needs a second build system (CMake/Meson/autotools) or a
  language runtime that is not already a build dependency.
* A default run slower than the underlying suite, or failure output that
  requires a re-run to understand.
* A bless mode that can silently rewrite the wrong expectation.

## 6. Constraints

* Build wiring must go into `Makefile.in` files (GNU make generated by
  `make makefiles` from `Makefile.in` + `conf/makedefs.out`).
* Mocks need `shared=yes dynamicmaps=no`; the default build is static. The
  configuration is detected from `conf/makedefs.out` so mock-dependent targets
  report `SKIP: requires shared` instead of failing to link.
* Perl is already a build dependency (`mantools/` is Perl). `TAP::Harness` and
  `TAP::Parser` are core on Perl 5.34 (macOS system perl) and 5.38 (Ubuntu
  24.04), so a Perl driver adds nothing. `TAP::Formatter::JUnit` is *not* core,
  so JUnit is written by our own code.
* macOS has no `timeout(1)`, so timeouts are implemented in the driver.
* `src/global/test_main.c` already exists in `libglobal.a` and owns the symbol
  `test_main`. The layer B library must not use that name.
* The GitHub repository root is the parent of the tree, so workflows live at
  `.github/workflows/` there while harness code lives in
  `postfix-3.11.8/tests/`.

## 7. Approaches considered

**A. Wrap the existing targets with TAP + a `TAP::Harness`-based runner (chosen).**
The suite is process-and-exit-code shaped, so a protocol plus a runner fits it
exactly; `TAP::Harness` is core Perl and provides parallelism, per-test timing, a
summary, and `# TODO` semantics that map directly onto quarantine. Zero new
dependencies, and it carries the C unit tests once they emit TAP.

**B. Adopt cmocka (or Criterion).** Good for new unit tests, but it covers only
the 28 dedicated C programs and none of the 319 golden tests, adds a library
dependency, and creates a second reporting path. Rejected as the primary tool;
its feature set is covered by a library in `src/testing`, which already exists
and already links.

**C. Adopt kyua/ATF.** Feature-wise the best fit, and it runs shell and C tests,
but it is a platform dependency every contributor must install, and expressing
377 existing Makefile targets as ATF tests means rewriting all of them. Rejected.

**D. Script `make -i tests` and grep.** Cheapest, and what people do today. It
cannot distinguish crash from diff mismatch, has no timeout, no baseline, no
machine-readable output, so CI cannot gate on it. Rejected.

## 8. Layer A — the runner

### 8.1 Files

```
postfix-3.11.8/tests/
├── README.md              how to run, add a test, quarantine a test, bless
├── run                    the driver (Perl, core modules only)
├── mkmanifest             regenerate/verify the manifest (Perl)
├── manifest.tsv           generated, committed, verified by CI
├── overrides.tsv          hand-maintained kind/protocol/lane/requires
├── known-issues.tsv       quarantine list, committed, with reasons
├── bless/diff, bless/cmp  PATH shims used only by --bless
├── KNOWN-ISSUES.md        backlog: every quarantined target and why
└── results/               generated: logs/, tap/, junit.xml  (gitignored)
```

### 8.2 The manifest

`manifest.tsv`, one row per leaf target:

```
dir<TAB>target<TAB>kind<TAB>protocol<TAB>lane<TAB>requires
src/util<TAB>valid_hostname_test<TAB>golden<TAB>exit<TAB>serial<TAB>-
src/global<TAB>nbdb_process_test<TAB>program<TAB>tap<TAB>serial<TAB>shared
src/dns<TAB>mxonly_test<TAB>golden<TAB>exit<TAB>serial<TAB>network
```

* `kind`: `golden` | `program` | `script` | `compile-only`.
* `protocol`: `exit` (runner wraps the exit status in TAP) or `tap` (the program
  emits TAP; layer B).
* `lane`: `serial` (default) | `parallel`. No directory is parallel-safe today;
  the column exists so a future hermetic test can opt in.
* `requires`: `-` or a capability (`shared`, `sqlite`, `lmdb`, `cdb`, `network`,
  `dict`). If the probe fails → `# SKIP: missing <capability>`.

`mkmanifest` derives **dir+target** from each `src/*/Makefile.in` `tests:`
prerequisite list, expanding aggregates (`dict_tests`, `name_mask_tests`,
`json_tests80-90`, `tls_*_tests`, `cleanup_masquerade_test`) to leaves. Every
such list is a plain token list — no `$(VAR)`, no conditionals — so text parsing
is exact. The 3 build prerequisites are excluded by an explicit ignore list.
The other four columns are **not** derivable (target naming is inconsistent:
`test`, `test1…test92`, `no-a-test`, `2template_test`, `proxymap` targets with no
"test" in the name), so they live in `overrides.tsv` and are merged at
generation. Regeneration therefore never clobbers curated data, and a migrated
test becomes `protocol=tap` by adding one override row.

The merged manifest is committed. `mkmanifest --check` fails if a `Makefile.in`
gained a target the manifest lacks, if the manifest lists a target that no
longer exists, or if an override names a dead target. It also lists
test-named targets that are deliberately **not** in `make tests`
(`root_tests`, `broken-tests`, `postconf test77`, `util sane_basename_test`,
`myaddrinfo4_test`, `find_inet_test`, `global surrogate_test`) so nobody
mistakes them for omissions.

### 8.3 Execution model

* **Build pre-flight, then tests.** `tests/run` runs `make -j` and `make update`
  first and aborts with exit 2 if either fails. Mandatory: `make tests` alone is
  broken by directory ordering, and `update` is what populates
  `lib/libtesting.a` and `include/*.h`. Without it, a dirty tree lets `src/util`
  relink libraries that other directories are testing. `make check` therefore
  means "build if needed, then test", and a build failure reports as one build
  failure, not 300 test failures.
* **Directory-level parallelism, strictly serial inside a directory.** The
  shared `junk`/`*.tmp` filenames make in-directory parallelism incorrect.
  Default `-j` = CPUs, capped at the number of directories with work.
* Each target runs as `make -s <target>` with that directory as cwd, so make's
  own prerequisites still apply.
* Per-target timeout (default 120 s), enforced in the driver: fork a process
  group, `SIGTERM` at expiry, `SIGKILL` after a grace period, so `make`'s
  children die too.
* Environment is normalised: `TMPDIR` → per-run scratch, `NORANDOMIZE=1`,
  `SHLIB_ENV`/`VALGRIND` passed through if set, `TERM=dumb`. `LC_ALL` is left
  alone deliberately; locale sensitivity is a known issue, not something to
  paper over.
* Results in `tests/results/`: `logs/<dir>/<target>.log` (full output, always),
  `tap/suite.tap`, `junit.xml`.

### 8.4 TAP contract

One TAP test per make target:

```
TAP version 13
1..1
ok 1 - src/util/valid_hostname_test
```

Failures carry the reason and the log tail:

```
not ok 1 - src/util/unescape_test
# failure: output mismatch
# log: tests/results/logs/src/util/unescape_test.log
#   7c7
#   < 0000060  p t t o : < w i e t s e @ 317 200
#   ---
#   > 0000060  p t t o : < w i e t s e @ π **
```

`protocol=tap` targets pass through unchanged; the driver only enforces the
timeout and captures output.

Exit status is interpreted explicitly, because a crash must never look like a
diff mismatch:

| status | reported as |
|---|---|
| 0 | `ok` |
| 139 / 134 / 136 / 137 | `crash (SIGSEGV / SIGABRT / SIGFPE / SIGKILL)` |
| 127 | `missing dependency or command` |
| timeout | `timeout after Ns` |
| other | `make failed (exit N)` |

### 8.5 Quarantine and capability probes

`known-issues.tsv`, one row per known-bad target:

```
pattern<TAB>platform<TAB>config<TAB>reason<TAB>ref
src/global/fold_addr_test	darwin	any	glibc golden file: UTF-8 casefold differs from BSD libc	#1
src/global/nbdb_process_test	any	shared	mock/fixture globals need shared=yes	#7
```

* `pattern` is fnmatch over `<dir>/<target>`; `platform` `any|darwin|linux`;
  `config` `any|static|shared`.
* A matching target that fails → `not ok N - … # TODO <reason>`, counted as an
  expected failure.
* A matching target that **passes** → `XPASS` in the summary plus a non-fatal
  warning; `--strict-xpass` makes it fatal, so the list cannot rot.
* A target whose `requires` probe fails → `# SKIP: missing <capability>`.

**Policy: an unlisted failure is a real failure.** The file is keyed
`(pattern, platform, config)` with no "it varies" escape hatch. Machine-dependent
failures go through probes instead: `requires=dict` for
`/usr/share/dict/words`, `requires=sqlite|lmdb|cdb` for map backends,
`requires=network` for the 22 live-DNS targets, which are **off by default** and
enabled with `--network`. DNS targets are never promoted to TODO — that would
make them `XPASS` on machines with working DNS — they are skipped unless asked
for, and listed as a hermeticity backlog.

The baseline is produced by a CI job on the same pinned image that enforces it
(§10), never transcribed from a laptop.

### 8.6 `--bless`

Regenerating expected output must be deliberate and reviewable:

* `--bless` **requires** an explicit `--filter` or target arguments. There is no
  "bless everything".
* Implementation: `tests/bless/` holds `diff` and `cmp` shims, placed first on
  `PATH` only for a bless run. A shim rewrites an expectation only when one
  operand is a plain path ending in `.ref`; otherwise it `exec`s the real
  binary. This means **no recipe is edited** — the alternative (a tree-wide
  `$(GOLDEN_DIFF)` convention across 16 `Makefile.in` files) would have bought
  the same UX at the cost of diverging every recipe from upstream.
* Safety comes from that `.ref` condition: the `cmp -s lib … ../lib/lib…`
  lines in `update:` recipes carry no `.ref` operand and pass through untouched.
* Writes are atomic (temp + rename), each rewrite prints
  `BLESS <path>`, and the run ends with `git diff --stat -- '*.ref'` so the
  developer reviews the change like code.
* Comparisons where the expectation is not a filesystem argument
  (`sed … | diff - test68.tmp`, `… | diff map-x2.ref -`) **cannot** be blessed;
  they are reported as `cannot bless (expectation is piped)` and must be edited
  by hand.
* Blessed targets exit 0 for a diff mismatch, so a bless run reports what it
  rewrote instead of a wall of failures. Every other failure class (crash,
  timeout, missing command) still fails.

### 8.7 Driver CLI

```
tests/run [-j N] [-t SECS] [--config auto|static|shared] [--filter PATTERN]
          [--list] [--junit FILE] [--strict-xpass] [--network] [--bless]
          [--valgrind] [-v] [TARGET...]
```

`--config auto` reads `conf/makedefs.out`. `--filter`/positional targets select
by fnmatch on `<dir>/<target>`; `--list` prints the resolved set. Exit codes:
`0` passed or known-broken, `1` real failure, `2` harness/build error.

### 8.8 Wiring

* Top-level `Makefile.in`: `check:` → `tests/run`, `update-manifest:` →
  `mkmanifest`. `make tests` stays untouched (escape hatch, documented).
* `TESTS=…` → `--filter`, `JOBS=…` → `-j`, `TEST_TIMEOUT=…` → `-t`.

## 9. Layer B — the unit-test library

### 9.1 Files

```
postfix-3.11.8/src/testing/ptest.h    public API
postfix-3.11.8/src/testing/ptest.c    driver: TAP output, fork isolation, filter
```

Added to `src/testing/Makefile.in`'s `LIB_OBJ`/`HDRS` so they ship in
`libtesting.a` and `include/` like the mocks. The name is `ptest`, not
`test_main`, because `src/global/test_main.c` already owns that symbol in
`libglobal.a`.

### 9.2 API

Existing case tables carry per-case data by embedding extra fields after the
label, and 14 of 21 drivers pass the case pointer into the action. Keep that:

```c
struct PTEST_CASE {
    const char *label;
    int       (*action)(const struct PTEST_CASE *);
    void      (*setup)(void);      /* optional, runs in the forked child */
    void      (*teardown)(void);   /* optional, runs in the child, even on fail */
};

/* Instantiates main() in the test's own translation unit — mandatory, because
 * tests have #ifdef USE_TLS twin mains, unused_argc signatures, and per-file
 * global names. The stride lets prefix-embedded case tables work as-is. */
#define PTEST_MAIN(cases) \
    int main(int argc, char **argv) { \
        return ptest_run(argc, argv, (const struct PTEST_CASE *)(cases), \
                         sizeof((cases)[0]), \
                         sizeof(cases) / sizeof((cases)[0]) - 1); \
    }

int ptest_run(int argc, char **argv, const struct PTEST_CASE *base,
              size_t stride, size_t count);
```

Tables stay NULL-label terminated, as they are today. There is no separate
fixture object: cases run in a forked child, so a "shared setup result" cannot
mean anything except read-only data, and read-only data is what the embedded
per-case fields already hold.

Assertions record `file:line`, want/got, and the label, and print TAP
diagnostics. The set is driven by the audit of the 19 helpers currently
duplicated across the suite:

```c
PTEST_INT(want, got)      PTEST_UINT(want, got)    PTEST_BOOL(want, got)
PTEST_PTR(want, got)      PTEST_STR(want, got)     /* NULL != "" */
PTEST_STR_SUBSTR(hay, needle)
PTEST_MEM(want, got, len) PTEST_ARGV(want_argv, got)
PTEST_MSG_NONE(capture)   PTEST_MSG_HAS(capture, substr)  PTEST_MSG_EXACT(...)
PTEST_SKIP(fmt, ...)      PTEST_FAIL(fmt, ...)
```

Three semantic traps the audit found, which the API must not repeat:
`match_cpp` swaps want/got (`mock_spawn_command.c:163`), `match_cstr` treats
`NULL` and `""` as different while `dict_get_and_verify` treats an empty
capture as "no message", and message matching is sometimes exact (including the
`"find_inet: warning: "` prefix) and sometimes substring. `PTEST_STR` is
NULL-strict, `PTEST_STR_SUBSTR` is explicit about substring matching, and
`PTEST_MSG_EXACT` exists so exact-prefix expectations are expressible.

`PTEST_EXPECT_FATAL(expr, want_msg)` forks, runs `expr`, and accepts either
disposition Postfix uses: `WIFEXITED && WEXITSTATUS == 1` for `msg_fatal`
(`_exit(1)` in `src/util/msg.c`) or `WIFSIGNALED && SIGABRT` for `msg_panic`,
with the captured message matched through a pipe. Fork is chosen over
interposing `msg_fatal`, because it works in the static build too and leaves no
global state behind; a `mock_msg.c` interposer is the documented alternative for
cases that must continue after the fatal, and is what the two upstream TODOs
(`nbdb_redirect_test.c:452`, `nbdb_surrogate_test.c:137`) would need.

### 9.3 Driver behaviour

* Emits `TAP version 13`, `1..N`, `ok`/`not ok` per case with diagnostics, and
  `# PASS=n FAIL=m SKIP=k` on stderr. One TAP producer, so `prove` and CI both
  work.
* **Forks per case by default**: a segfault is reported as `crash (SIGSEGV)`
  against the case that caused it instead of killing the run. `--no-fork` for
  debugger work. Mocks are reset between cases where the audit found them
  sticky (`mock_open_as`/`mock_spawn_command` currently have no teardown).
* `--list` and `--filter REGEX` over labels. Filtering is only safe for programs
  without cross-case global state; the audit identified `nbdb_redirect`,
  `nbdb_util` and `dns_rr` as order-dependent, and the README says so.
* `PTEST_MAIN` runs the file's own global init in `main()` before `ptest_run()`
  (the `msg_vstream_init` + `var_*` pattern 23 of 24 files already use).

### 9.4 Polarity hazard

The suite disagrees with itself on what `PASS` means: 11 files use `PASS 0`, 6
use `PASS 1`, one uses `PASS 1`/`FAIL 2`, and `dns_rr_test` declares `PASS 0`
while returning nonzero on success. A mechanical conversion silently inverts
whichever camp is in the minority. Therefore: convert one file at a time, keep
each file's observable `RUN/PASS/FAIL` log format, and have CI assert on the
`PASS=n FAIL=m` summary line, not only on `$?`.

### 9.5 Migration

* First: `src/nbdb_reindexd/nbdb_process_test.c` — widest feature use (four mock
  families, conditional mock activation, `msg_capture`, `uid_t`/`gid_t`/
  `struct stat` args, accumulator verdict). Second: `nbdb_redirect_test.c`.
* Then the small `src/util` programs and the remaining table-driven files.
* **Last:** `haproxy_srvr_test.c` (70 runtime-generated cases, in-place table
  mutation) and `smtpd_peer_test.c` (four separate loops, no `TEST_CASE`).
* **Leave alone:** `util/stream_test.c`, `util/dict_test.c` (interactive),
  `bounce/*_tester.c` (positional-arg driver), `postscreen/postscreen_tests.c`
  (production code despite the name).
* One binary per test file is mandatory: the audit found duplicate global
  symbols across files (`var_db_type`, `var_cache_db_type`,
  `var_nbdb_cust_map`, `parsed_allow_*`, `test_fatal_jbuf`), so no shared `main`
  and no merged binary.
* Replace per-target link rules with one pattern rule per directory:
  `%_test: %_test.o $(TESTLIB)` → `$(CC) $(CFLAGS) -o $@ $@.o $(TESTLIB) $(LIB) $(LIBS) $(SYSLIBS)`.
  Migrated files drop their `main()`, their private `match_*` helpers, and the
  `-DTEST`/`mv $@.o junk` dance. Unmigrated programs keep working unchanged.

## 10. CI

`.github/workflows/tests.yml` at the repository root, on **pinned images**
(`ubuntu-24.04`, `macos-14`) — the committed baseline must be measured on the
same libc and package set that enforces it.

| leg | config | why |
|---|---|---|
| ubuntu-24.04 | `shared=yes dynamicmaps=no` | the leg where mock-based tests run |
| ubuntu-24.04 | default (static) | the plain build still builds and its golden tests pass |
| macos-14 | `shared=yes dynamicmaps=no` | catches BSD-vs-glibc drift on the developer's platform |

Plus one compile-only step in the shipping configuration (`shared=yes
dynamicmaps=yes`), so what actually ships is built even though mocks cannot
interpose there.

Each leg: install deps, `make makefiles`, `make check -j` (which does its own
build pre-flight), upload `tests/results/` as an artifact. The gate is the
`make check` exit code; JUnit is uploaded for reading, not parsed for the verdict
(no extra action dependency). Linux also runs `tests/mkmanifest --check`.

**Baseline producer.** A manual-dispatch job on the same pinned images runs the
suite and prints ready-to-paste `known-issues.tsv` rows for every failing
target. Refreshing the baseline is one button, not a transcription exercise.

## 11. Local defaults and repository hygiene

* **Recommended local loop: `make makefiles shared=yes dynamicmaps=no`, `make`,
  `make check`** — the only configuration where mock-based tests run at all.
  `tests/README.md` and `TESTING` say so. Static stays supported (CI leg) and
  skips `requires=shared` targets.
* `postfix-3.11.8/.gitignore`: objects, archives, generated `Makefile`s, test
  binaries, `tests/results/`, `*.tmp`, `testdb.*`, `junk`. A build currently
  leaves ~1400 untracked files.
* `postfix-3.11.8/Makefile` is tracked by the import but overwritten by
  `make makefiles`. Proposal (my call): untrack and ignore it; the pristine copy
  stays on disk and in the original tarball.

## 12. Acceptance criteria

1. `make check` on a tree with a stale build performs its build pre-flight, then
   runs every leaf target in `manifest.tsv`, does not stop early, and exits 0
   when only quarantined targets fail. A broken assertion in
   `src/util/vstring.c` → exit 1; a compile error → exit 2 reported as a build
   failure.
2. A failure in `src/util` does not hide `src/smtpd` results.
3. A hanging target is killed at the timeout and reported as `timeout`.
4. A segfaulting target reports `crash (SIGSEGV)`, distinct from a diff
   mismatch (verified against `mail_addr_find_test`, already crashing).
5. `-j8` and `-j1` produce the same verdict; wall time on
   `shared=yes dynamicmaps=no` is well under a minute on this machine.
6. `mkmanifest --check` fails on a new unlisted target, on a stale target, and
   on an override naming a dead target.
7. `--strict-xpass` makes a quarantined-but-now-passing target fatal; a plain
   run reports it as `XPASS` with its reason.
8. A quarantined failure appears in the summary with reason and log path; a
   `requires`-gated target reports `SKIP: missing <capability>` and is counted.
9. `--bless --filter vstream` rewrites only the expected `.ref`, prints
   `BLESS <path>`, ends with a `git diff --stat` of `.ref` files, and does not
   touch library-copy `cmp` invocations. `--bless` without a filter refuses to
   run. A piped-expectation target reports `cannot bless`.
10. Layer B: `nbdb_process_test` emits multi-line TAP, `--filter`/`--list` work,
    a broken assertion yields `not ok` with `file:line`, a deliberate segfault is
    attributed to its case, `PTEST_SKIP` shows `# SKIP`, and
    `PTEST_EXPECT_FATAL` passes for both a `msg_fatal` (exit 1) and a
    `msg_panic` (SIGABRT).
11. `tests/README.md` and `TESTING` document run/add/quarantine/bless, and CI is
    green on both Linux legs and the macOS leg.

## 13. Rollout

| step | content | done when |
|---|---|---|
| A1 | manifest generator + driver + TAP + logs + timeouts | `tests/run --list` matches the suite; targets run and report |
| A2 | measured baselines → `known-issues.tsv` + capabilities (Linux static/shared, macOS shared) | `make check` exits 0 on an unmodified tree, honestly |
| A3 | `--bless` with the PATH shims | acceptance 9 |
| A4 | `make check`, CI workflow, `.gitignore` | green CI on push |
| B1 | `ptest.h`/`ptest.c` + pattern rule | a migrated test emits TAP and passes |
| B2 | migrate `nbdb_process_test`, `nbdb_redirect_test`, 2–3 `src/util` programs | old driver code gone from those files |
| B3 | migrate the rest, hardest last | tracked as backlog in `tests/KNOWN-ISSUES.md` |

A must land before B; A1–A3 are independently useful.

## 14. Decisions taken during review

* Manifest parsing is text-based (safe: one token per line, no variables or
  conditionals); curated columns live in `overrides.tsv` so regeneration is
  non-destructive.
* The runner does a build pre-flight (`make` + `make update`, exit 2 on failure)
  rather than assuming a built tree.
* Local default is `shared=yes dynamicmaps=no`.
* The case action keeps its `const struct PTEST_CASE *` argument, with a
  stride-based driver so embedded per-case data works; tables stay
  NULL-terminated.
* Blessing is done with PATH shims instead of a tree-wide recipe convention,
  delivering the requested UX without diverging 16 `Makefile.in` files from
  upstream.

## 15. Left to the builder

* `TAP::Harness` vs. a hand-rolled fork loop inside `run`: either, as long as
  `-j`, timeout, TODO/XPASS and JUnit behave as specified.
* Human summary formatting, as long as it names failing targets, reasons and log
  paths, and prints attempted/skipped/quarantined totals.
* Whether JUnit is always written or only with `--junit`.
* Exact probe implementations (`shared` from `conf/makedefs.out`; map backends
  by feature-probing the built tree; `dict` and `network` by host checks).
