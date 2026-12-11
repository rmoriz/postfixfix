# Postfix Test Harness Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make the existing 377-target Postfix test suite runnable, attributable and CI-gated with `make check`, add a deliberate `--bless` path for golden files, and add a reusable `ptest` assertion/fixture library for C unit tests — without replacing the build system or adding dependencies.

**Architecture:** Layer A is a Perl driver (`tests/run`) over a committed manifest of leaf `make` targets. It runs each target in its own process with a timeout, directory-level parallelism and serial-within-directory ordering, emits TAP plus JUnit, and quarantines measured pre-existing breakage through a `# TODO` file. Layer B is `src/testing/ptest.{h,c}`: a shared driver that instantiates `main` per translation unit, forks per case, and emits TAP, replacing the per-file `TEST_CASE` loops one file at a time.

**Tech Stack:** GNU make (generated from `Makefile.in`), C99, Perl 5.34+ core modules only (`TAP::Harness`, `TAP::Parser`, `POSIX`, `Time::HiRes`, `Getopt::Long`, `File::Basename`), POSIX sh, GitHub Actions.

**Spec:** `docs/superpowers/specs/2026-12-11-test-harness-design.md`

## Global Constraints

- No new build/runtime dependency. Perl must use core modules only; no CPAN. Shell must be POSIX `sh`.
- The tree root is `postfix-3.11.8/`. `tests/run` and `tests/mkmanifest` resolve it as the parent of their own directory; they must work when invoked from any cwd.
- TSV files (manifest, overrides, known-issues) are tab-separated, LF-terminated, no header, `#` starts a comment line, sorted by `dir` then `target`.
- `tests/run` exit codes: `0` pass or known-broken, `1` real failure, `2` harness/build error.
- TAP output is `TAP version 13` followed by a `1..N` plan and one result line per target: `ok N - <dir>/<target>`, `not ok N - <dir>/<target>`, with `# …` diagnostic lines. Quarantined failures append ` # TODO <reason>`; skips append ` # SKIP <reason>`.
- Mock-based tests require `shared=yes dynamicmaps=no`; the default local loop is that configuration.
- New C code compiles under the tree's `WARN` flags (`-Wmissing-prototypes -Wformat -Wall …`), uses the project style (tabs, K&R braces, `/* */` comments), and every non-static function has a prototype in a header.
- `src/global/test_main.c` owns the symbol `test_main`; the layer B library must never define it.
- Never edit a recipe in `src/*/Makefile.in` for the test harness, except adding `tests:` prerequisites in `src/testing/Makefile.in` (Task 12) and the top-level `check:` target (Task 8).

## Review Focus

The spec implies these five failure modes; each has a test in the task that owns the code.

1. **A target vanishes from the run.** A test target removed from (or added to) a `Makefile.in` silently changes what runs. Expected: `mkmanifest --check` fails and names the difference (Task 1).
2. **A target hangs.** DNS tests and deadlocks can block forever. Expected: killed at the timeout, reported as `timeout after Ns`, suite continues (Task 3).
3. **A target crashes.** A segfault must never be reported as a golden-file mismatch. Expected: `crash (SIGSEGV)` classification, distinct reason string (Task 3).
4. **`--bless` rewrites something it should not** — a piped expectation, or a `cmp` in an `update:` recipe. Expected: worktree unchanged outside blessed `.ref` files (Task 7).
5. **A migration inverts a test.** Files disagree on `PASS 0` vs `PASS 1`. Expected: the migrated program still prints `PASS=n FAIL=m` with the same meaning, and a deliberately broken assertion fails (Tasks 12–13).

---

### Task 1: Manifest generator, overrides, repository hygiene

**Files:**
- Create: `postfix-3.11.8/tests/mkmanifest`
- Create: `postfix-3.11.8/tests/overrides.tsv`
- Create: `postfix-3.11.8/tests/manifest.tsv` (generated, committed)
- Create: `postfix-3.11.8/.gitignore`
- Modify: git index only (`git rm --cached postfix-3.11.8/Makefile`)

**Interfaces:**
- Consumes: nothing.
- Produces: `tests/mkmanifest` (no args) rewrites `tests/manifest.tsv`; `tests/mkmanifest --check` verifies and exits 0/1. Manifest columns: `dir`, `target`, `kind`, `protocol`, `lane`, `requires`. Overrides columns: `key` (`<dir>/<target>`), `kind`, `protocol`, `lane`, `requires`.

- [ ] **Step 1: Write the failing check for the manifest contents**

Create `postfix-3.11.8/tests/mkmanifest` with only:

```perl
#!/usr/bin/perl
use strict;
use warnings;
die "not implemented\n";
```

- [ ] **Step 2: Run it to verify it fails**

Run: `postfix-3.11.8/tests/mkmanifest --check`
Expected: exit 1, `not implemented`.

- [ ] **Step 3: Implement `mkmanifest`**

Requirements pinned by this task:
- Tree root = `dirname(dirname(realpath($0)))`.
- For each `postfix-3.11.8/src/*/Makefile.in`, read the logical lines of the `tests:` rule (joining `\` continuations) and take every token after `tests:`.
- Recursively expand tokens that are themselves the name of a rule whose recipe is empty and whose prerequisites are all targets (aggregates such as `dict_tests`, `name_mask_tests`, `json_tests80-90`, `tls_certkey_tests`, `cleanup_masquerade_test`); stop at tokens that have a recipe.
- Exclude the three build prerequisites `all`, `update` and any token for which no rule exists.
- Read `tests/overrides.tsv`, key on `<dir>/<target>`, default `kind=golden`, `protocol=exit`, `lane=serial`, `requires=-`.
- Write `tests/manifest.tsv` sorted by dir then target, with a leading `# generated by tests/mkmanifest -- do not edit` line.
- `--check` recomputes and compares; on mismatch print the added/removed/override-orphan keys to stderr and exit 1.

- [ ] **Step 4: Run the generator and verify the counts**

Run:
```bash
cd postfix-3.11.8 && tests/mkmanifest
awk -F'\t' '!/^#/ && NF {print $1}' tests/manifest.tsv | sort -u | wc -l   # 16
awk -F'\t' '!/^#/ && NF' tests/manifest.tsv | wc -l                      # 377
grep -cP '\tsrc\b|/all$|\tupdate$' tests/manifest.tsv                     # 0
```
Expected: `16`, `377`, `0`.

- [ ] **Step 5: Verify `--check` catches drift (Review Focus 1)**

Run:
```bash
cd postfix-3.11.8 && cp src/util/Makefile.in /tmp/mk.$$
printf '\ntests: new_made_up_test\n' >> src/util/Makefile.in
tests/mkmanifest --check; echo "exit=$?"      # exit=1, mentions src/util/new_made_up_test
cp /tmp/mk.$$ src/util/Makefile.in
tests/mkmanifest --check; echo "exit=$?"      # exit=0
```

- [ ] **Step 6: Seed the overrides and .gitignore, untrack the generated Makefile**

`tests/overrides.tsv` initially contains one row per target that is not `golden`/`exit`/`serial`/`-` (the `compile-only` targets, the `src/bounce` tester, and every program from the audit that is `program`). `.gitignore` covers `*.o`, `*.a`, `*.so`, `*.dylib`, `src/*/Makefile`, `tests/results/`, `*.tmp`, `testdb.*`, `junk`, and the test binaries listed in `TESTPROG`. Then `git rm --cached postfix-3.11.8/Makefile` and add `postfix-3.11.8/Makefile` to `.gitignore`.

Run: `git status --porcelain | wc -l`
Expected: small (no build artifacts).

- [ ] **Step 7: Commit**

```bash
git add postfix-3.11.8/tests/mkmanifest postfix-3.11.8/tests/manifest.tsv postfix-3.11.8/tests/overrides.tsv postfix-3.11.8/.gitignore
git commit -m "tests: add manifest generator for the existing suite"
```

---

### Task 2: `tests/run` — discovery, selection, TAP, logs

**Files:**
- Create: `postfix-3.11.8/tests/run`

**Interfaces:**
- Consumes: `tests/manifest.tsv` from Task 1.
- Produces: `tests/run --list`, `--filter PATTERN`, positional targets, exit codes 0/1/2. Function `glob_to_re($pattern)`; result record `{dir,target,kind,protocol,lane,requires,status,reason,log,dur}`.

- [ ] **Step 1: Write the failing test**

```bash
cd postfix-3.11.8
tests/run --list | wc -l                                  # expect 377
tests/run --list --filter 'src/util/valid_hostname_test'  # expect exactly that line
```

- [ ] **Step 2: Run it to verify it fails**

Run: `tests/run --list`
Expected: `No such file or directory`.

- [ ] **Step 3: Implement selection and single-target execution**

Requirements:
- Options via `Getopt::Long`: `--list`, `--filter=s`, `--jobs|j=i`, `--timeout|t=f`, `--config=s`, `--junit=s`, `--strict-xpass`, `--network`, `--bless`, `--valgrind`, `--emit-baseline`, `-v`.
- Glob → regex locally (`*` → `.*`, `?` → `.`, escape the rest); match against `<dir>/<target>`.
- For each selected target: `mkdir -p tests/results/logs/<dir>`, run `make -s <target>` with cwd `<tree>/<dir>`, stdout+stderr redirected to the log file.
- Emit `TAP version 13`, `1..N`, then one `ok`/`not ok` line per target; on failure append up to 40 lines of log tail as `# ` diagnostics plus `# log: <path>`.
- `--list` prints `<dir>/<target>` one per line, no TAP.

- [ ] **Step 4: Run it to verify it passes**

```bash
cd postfix-3.11.8 && tests/run --filter 'src/util/valid_hostname_test'
# TAP version 13 / 1..1 / ok 1 - src/util/valid_hostname_test
tests/run --filter 'src/util/valid_hostname_test'; echo "exit=$?"   # exit=0
```

- [ ] **Step 5: Verify a real failure is reported**

```bash
tests/run --filter 'src/util/unescape_test'; echo "exit=$?"         # exit=1, not ok, diagnostics
```

- [ ] **Step 6: Commit**

```bash
git add postfix-3.11.8/tests/run
git commit -m "tests: add TAP runner with selection and per-target logs"
```

---

### Task 3: Failure classification and timeouts

**Files:**
- Modify: `postfix-3.11.8/tests/run`

**Interfaces:**
- Produces: `classify_status($wait_status, $timed_out)` returning one of `ok`, `output mismatch`, `make failed (exit N)`, `missing dependency or command (exit 127)`, `crash (SIGSEGV|SIGABRT|SIGFPE|SIGKILL)`, `timeout after Ns`.

- [ ] **Step 1: Write the failing tests**

```bash
cd postfix-3.11.8
tests/run -t 0.001 --filter 'src/util/valid_hostname_test'   # expect "timeout after 0.001s"
tests/run --filter 'src/global/mail_addr_find_test'          # expect "crash (SIGSEGV)"
```

- [ ] **Step 2: Run them to verify they fail**

Expected today: the timeout test hangs or reports `ok`; the crash test reports a generic `make failed`.

- [ ] **Step 3: Implement fork/exec with a process group and timeout**

Requirements:
- `fork`; in the child `POSIX::setsid()`, `chdir` to the directory, `open` the log to STDOUT/STDERR, `exec` `make -s <target>`.
- In the parent poll `waitpid(WNOHANG)` every 10 ms via `Time::HiRes::sleep`; at timeout send `SIGTERM` to the group, wait 2 s, then `SIGKILL`.
- Map `WIFSIGNALED` via `POSIX::WTERMSIG` to the signal name; map 139/134/136/137 from `WEXITSTATUS` too (a shell can mask a signal).
- `-t` accepts fractions; default 120.

- [ ] **Step 4: Verify both classifications**

Repeat Step 1's commands. Expected: `not ok … # failure: timeout after 0.001s` and `not ok … # failure: crash (SIGSEGV)`, both exit 1, and the suite continues past them.

- [ ] **Step 5: Commit**

```bash
git add postfix-3.11.8/tests/run
git commit -m "tests: classify crashes and enforce per-target timeouts"
```

---

### Task 4: Parallel execution, summary, JUnit

**Files:**
- Modify: `postfix-3.11.8/tests/run`

**Interfaces:**
- Produces: `run_parallel(\@targets, $jobs)` scheduling one worker per directory; `write_junit($path, \@results)`; summary line format:
  `SUMMARY: <attempted> targets, <ok> ok, <failed> failed, <known> known-broken, <skipped> skipped, <xpass> xpass (wall <s>s, jobs <n>)`.

- [ ] **Step 1: Write the failing test**

```bash
cd postfix-3.11.8
tests/run -j 8 --filter 'src/util/*' >/tmp/j8.tap 2>/tmp/j8.err; echo "j8=$?"
tests/run -j 1 --filter 'src/util/*' >/tmp/j1.tap 2>/tmp/j1.err; echo "j1=$?"
diff <(grep -c '^ok\|^not ok' /tmp/j8.tap) <(grep -c '^ok\|^not ok' /tmp/j1.tap)
grep '^SUMMARY' /tmp/j8.err
```

- [ ] **Step 2: Run it to verify it fails**

Expected: `-j` ignored (same wall time, no `SUMMARY` line).

- [ ] **Step 3: Implement the scheduler and report**

Requirements:
- Group selected targets by `dir`; at most `$jobs` directories in flight; within a directory run targets strictly sequentially (shared `junk`/`*.tmp` — never parallelise inside a directory).
- Preserve manifest order in the TAP output regardless of completion order.
- Summary always goes to stderr, even when TAP goes to stdout.
- `--junit FILE` writes `<testsuites>` with one `<testsuite name="<dir>">` per directory, `<testcase classname="<dir>" name="<target>" time="…">`, `<failure message="<reason>">` with log tail as text, `<skipped message="<reason>">` for skips, `<system-out>` with the log.
- Handle `SIGINT` by killing in-flight process groups and exiting 2.

- [ ] **Step 4: Verify**

Repeat Step 1. Expected: identical `ok`/`not ok` counts, `SUMMARY` line present, `-j 8` measurably faster than `-j 1` on `--filter 'src/*'`, `--junit /tmp/x.xml` produces well-formed XML (`python3 -c 'import xml.etree.ElementTree as E;E.parse("/tmp/x.xml")'`).

- [ ] **Step 5: Commit**

```bash
git add postfix-3.11.8/tests/run
git commit -m "tests: add directory-parallel execution, summary and JUnit output"
```

---

### Task 5: Build pre-flight, configuration and capability probes

**Files:**
- Modify: `postfix-3.11.8/tests/run`

**Interfaces:**
- Consumes: `postfix-3.11.8/conf/makedefs.out`.
- Produces: `read_config()` → `shared` boolean from `-DUSE_DYNAMIC_LIBS` in the `CC` line; `probe($capability)` for `shared`, `sqlite`, `lmdb`, `cdb`, `dict`, `network`; targets failing a probe report status `skip`.

- [ ] **Step 1: Write the failing tests**

```bash
cd postfix-3.11.8
# static tree: mock tests must skip, not fail to link
tests/run --config static --filter 'src/global/nbdb_process_test'   # ok … # SKIP requires shared
# network targets are opt-in
tests/run --filter 'src/dns/mxonly_test'                            # ok … # SKIP requires network
rm -rf lib; tests/run --filter 'src/util/valid_hostname_test'; echo "exit=$?"  # exit=2, build pre-flight failed
```

- [ ] **Step 2: Run them to verify they fail**

Expected: the mock test fails to link (duplicate symbols), the DNS test attempts a real query, and a missing `lib/` produces 377 confusing failures.

- [ ] **Step 3: Implement pre-flight and probes**

Requirements:
- Before the first target: `make -j<jobs>` then `make update` in the tree root; on non-zero exit print the failing command and exit 2 without running any test.
- `--config auto` detects from `conf/makedefs.out`; `static`/`shared` override it.
- `shared` probe = configured shared (`-DUSE_DYNAMIC_LIBS` present).
- `sqlite|lmdb|cdb` = token present in `DEFINED_MAP_TYPES`.
- `dict` = `-r /usr/share/dict/words`.
- `network` = `--network` given.
- A target whose `requires` probe fails gets `ok N - <key> # SKIP requires <capability>` and is counted in `skipped`.

- [ ] **Step 4: Verify**

Repeat Step 1: SKIP lines with reasons, exit 0, and exit 2 from the pre-flight case.

- [ ] **Step 5: Commit**

```bash
git add postfix-3.11.8/tests/run
git commit -m "tests: add build pre-flight and capability probes"
```

---

### Task 6: Quarantine and baseline emission

**Files:**
- Create: `postfix-3.11.8/tests/known-issues.tsv`
- Modify: `postfix-3.11.8/tests/run`

**Interfaces:**
- Consumes: `tests/known-issues.tsv` columns `pattern`, `platform`, `config`, `reason`, `ref`.
- Produces: TODO results, `xpass` accounting, `--emit-baseline` printing ready-to-paste rows for every failing target in the run.

- [ ] **Step 1: Write the failing tests**

```bash
cd postfix-3.11.8
tests/run --filter 'src/util/unescape_test'                          # not ok … # TODO glibc golden file
tests/run --strict-xpass --filter 'src/util/valid_hostname_test'      # exit 0
printf 'src/util/valid_hostname_test\tany\tany\tbogus\t#0\n' >> tests/known-issues.tsv
tests/run --filter 'src/util/valid_hostname_test'                     # ok … # TODO bogus (XPASS)
tests/run --strict-xpass --filter 'src/util/valid_hostname_test'; echo "exit=$?"  # exit=1
```

- [ ] **Step 2: Run them to verify they fail**

Expected: no TODO handling; `--strict-xpass` unknown; no XPASS accounting.

- [ ] **Step 3: Implement matching and accounting**

Requirements:
- Match `pattern` with `glob_to_re` against `<dir>/<target>`; `platform` is `any`, `darwin` or `linux` (from `$^O eq 'darwin'`); `config` is `any`, `static` or `shared`.
- Known-broken + failing → `not ok … # TODO <reason>`, counted `known`, does not affect the exit code.
- Known-broken + passing → `ok` plus a stderr warning `XPASS <key>: <reason>`; fatal under `--strict-xpass`.
- `--emit-baseline` prints `<pattern>\t<platform>\t<config>\t<failure reason>\t#TODO` for every non-quarantined failure, sorted.

- [ ] **Step 4: Verify**

Repeat Step 1; then remove the bogus row and `--emit-baseline` on a full run to produce the real file:

```bash
tests/run --emit-baseline >/tmp/baseline.tsv && wc -l /tmp/baseline.tsv   # ≈ number of real failures
```

Populate `tests/known-issues.tsv` from CI-produced baselines (Task 9), not from a laptop; every crash row gets a matching entry in `tests/KNOWN-ISSUES.md` (Task 14).

- [ ] **Step 5: Commit**

```bash
git add postfix-3.11.8/tests/known-issues.tsv postfix-3.11.8/tests/run
git commit -m "tests: add quarantine list with TODO and XPASS accounting"
```

---

### Task 7: `--bless` for golden files

**Files:**
- Create: `postfix-3.11.8/tests/bless/diff`
- Create: `postfix-3.11.8/tests/bless/cmp`
- Modify: `postfix-3.11.8/tests/run`

**Interfaces:**
- Produces: `--bless` mode that prepends `tests/bless` to `PATH` and sets `PTEST_BLESS=1` for the run; shims honour `PTEST_BLESS`.

- [ ] **Step 1: Write the failing tests**

```bash
cd postfix-3.11.8
git status --porcelain -- '*.ref' | wc -l                       # 0
tests/run --bless; echo "exit=$?"                               # exit=2, refuses without a filter
tests/run --bless --filter 'src/util/unescape_test'; echo "exit=$?"
git status --porcelain -- '*.ref' | wc -l                       # 1, src/util/unescape.ref
git checkout -- 'src/util/unescape.ref'
tests/run --bless --filter 'src/postconf/test68' 2>&1 | grep -i 'cannot bless'   # piped expectation
git status --porcelain | wc -l                                  # unchanged
```

- [ ] **Step 2: Run them to verify they fail**

Expected: `--bless` unknown; no rewrite.

- [ ] **Step 3: Implement the shims**

`tests/bless/diff` and `tests/bless/cmp`, `#!/bin/sh`:
- Resolve the real binary once at startup (`command -v diff` with `tests/bless` removed from `PATH`; hardcode `/usr/bin/diff`/`/usr/bin/cmp` as fallback).
- If `PTEST_BLESS` is unset → `exec` the real binary with all arguments.
- Scan arguments: skip options; collect operands. If exactly one operand ends in `.ref` and the other is a readable regular file (not `-`), then: write the other file to `<ref>.bless.$$` in the same directory, `mv` it over the `.ref`, print `BLESS <ref>` to stderr, exit 0.
- Otherwise (including any `-` operand) print `cannot bless: expectation is not a file argument` to stderr and `exec` the real binary unchanged.
- Never touch anything when the `.ref` path is not inside the tree.

`tests/run`: `--bless` without a filter or positional targets → exit 2 with `--bless requires --filter or explicit targets`. When active, prepend `$ROOT/tests/bless` to `PATH`, set `PTEST_BLESS=1`, treat `output mismatch` as `blessed` (not a failure), and after the run print `git diff --stat -- '*.ref'`.

- [ ] **Step 4: Verify all four cases from Step 1, plus Review Focus 4**

```bash
cd postfix-3.11.8
tests/run --bless --filter 'src/global/hash_fnv_test'    # update: cmp lines untouched
git status --porcelain | wc -l                            # unchanged
```

- [ ] **Step 5: Commit**

```bash
git add postfix-3.11.8/tests/bless postfix-3.11.8/tests/run
git commit -m "tests: add reviewable --bless for golden expectations"
```

---

### Task 8: `make check` wiring and documentation

**Files:**
- Modify: `postfix-3.11.8/Makefile.in`
- Create: `postfix-3.11.8/tests/README.md`
- Modify: `postfix-3.11.8/TESTING`

**Interfaces:**
- Produces: `make check [JOBS=n] [TESTS=pattern] [TEST_TIMEOUT=s]`, `make update-manifest`.

- [ ] **Step 1: Write the failing test**

```bash
cd postfix-3.11.8 && make makefiles >/dev/null && make -j8 >/dev/null && make check TESTS='src/util/valid_hostname_test'; echo "exit=$?"
```

- [ ] **Step 2: Run it to verify it fails**

Expected: `make: *** No rule to make target 'check'`.

- [ ] **Step 3: Add the targets**

In the top-level `Makefile.in`, add to the existing target group:

```make
check:
	sh ./tests/run $(if $(JOBS),-j $(JOBS)) $(if $(TESTS),--filter '$(TESTS)') $(if $(TEST_TIMEOUT),-t $(TEST_TIMEOUT))

update-manifest:
	sh ./tests/mkmanifest
```

`tests/README.md` documents: quickstart (`make makefiles shared=yes dynamicmaps=no && make && make check`), how to read the summary, how to run one target, how to add a layer B test, how to quarantine (with the rule that an unlisted failure is a real failure), how to bless, and the `make tests` escape hatch. `TESTING` is updated to point at `tests/README.md` and to state that `make check` is the entry point.

- [ ] **Step 4: Verify**

```bash
make check TESTS='src/util/valid_hostname_test'; echo "exit=$?"    # exit=0
make check TESTS='src/util/unescape_test'; echo "exit=$?"          # exit=0 if quarantined, 1 otherwise
make check JOBS=8 TEST_TIMEOUT=0.001 TESTS='src/util/*'; echo "exit=$?"  # 1, timeouts reported
```

- [ ] **Step 5: Commit**

```bash
git add postfix-3.11.8/Makefile.in postfix-3.11.8/tests/README.md postfix-3.11.8/TESTING
git commit -m "tests: wire make check and document the harness"
```

---

### Task 9: CI and the baseline producer

**Files:**
- Create: `.github/workflows/tests.yml`

**Interfaces:**
- Consumes: `make check`, `tests/mkmanifest --check`, `tests/run --emit-baseline`.

- [ ] **Step 1: Write the failing check**

Push the branch; expected: no workflow runs.

- [ ] **Step 2: Add the workflow**

Requirements:
- `on: [push, pull_request, workflow_dispatch]`.
- `test` job matrix: `{os: ubuntu-24.04, config: shared}`, `{os: ubuntu-24.04, config: static}`, `{os: macos-14, config: shared}`. No `-latest`.
- Ubuntu packages: `build-essential m4 libpcre2-dev libssl-dev libdb-dev libnsl-dev libsqlite3-dev liblmdb-dev bzip2`.
- Steps: checkout, install deps, `make makefiles` with `shared=yes dynamicmaps=no` when `config == shared`, `make -j$(nproc)`, `make check JOBS=$(nproc)`, `tests/mkmanifest --check` (Linux only), upload `postfix-3.11.8/tests/results/` as artifact `results-${{matrix.os}}-${{matrix.config}}` with `if: always()`.
- A `shipping-build` job on ubuntu-24.04 doing only `make makefiles shared=yes dynamicmaps=yes && make -j` (compile-only).
- A `workflow_dispatch`-only `baseline` job that runs `tests/run --emit-baseline` and prints the rows into the job summary (`$GITHUB_STEP_SUMMARY`).

- [ ] **Step 3: Verify**

Push to a branch and confirm three green `test` legs, one green `shipping-build`, and that the artifact contains `junit.xml` plus logs. Then dispatch `baseline` and confirm the summary contains TSV rows.

- [ ] **Step 4: Commit**

```bash
git add .github/workflows/tests.yml
git commit -m "ci: run make check on pinned Linux and macOS images"
```

---

### Task 10: `ptest` core — driver, fork isolation, assertions

**Files:**
- Create: `postfix-3.11.8/src/testing/ptest.h`
- Create: `postfix-3.11.8/src/testing/ptest.c`
- Create: `postfix-3.11.8/src/testing/ptest_test.c`
- Modify: `postfix-3.11.8/src/testing/Makefile.in` (add `ptest.c` to `SRCS`/`LIB_OBJ`, `ptest.h` to `HDRS`, add a `ptest_test` rule and `tests: ptest_test`)

**Interfaces:**
- Produces:

```c
struct PTEST_CASE {
    const char *label;
    int       (*action)(const struct PTEST_CASE *);
    void      (*setup)(void);
    void      (*teardown)(void);
};
int ptest_run(int argc, char **argv, const struct PTEST_CASE *base,
              size_t stride, size_t count);
#define PTEST_MAIN(cases) /* instantiates main() over (cases) */
void ptest_assert_int(const char *file, int line, const char *expr, long want, long got);
void ptest_assert_str(const char *file, int line, const char *expr, const char *want, const char *got);
void ptest_assert_bool(const char *file, int line, const char *expr, int want, int got);
void ptest_assert_ptr(const char *file, int line, const char *expr, const void *want, const void *got);
void ptest_skip(const char *file, int line, const char *fmt, ...);
void ptest_fail(const char *file, int line, const char *fmt, ...);
#define PTEST_INT(want, got)   ptest_assert_int(__FILE__, __LINE__, #got, (long)(want), (long)(got))
#define PTEST_STR(want, got)   ptest_assert_str(__FILE__, __LINE__, #got, (want), (got))
#define PTEST_BOOL(want, got)  ptest_assert_bool(__FILE__, __LINE__, #got, (want), (got))
#define PTEST_PTR(want, got)   ptest_assert_ptr(__FILE__, __LINE__, #got, (want), (got))
#define PTEST_SKIP(...)        ptest_skip(__FILE__, __LINE__, __VA_ARGS__)
#define PTEST_FAIL(...)        ptest_fail(__FILE__, __LINE__, __VA_ARGS__)
```

- [ ] **Step 1: Write the failing test**

`src/testing/ptest_test.c`: three cases — `int_passes` (`PTEST_INT(2, 1+1)`), `str_passes` (`PTEST_STR("a", "a")`), `negative_selftest` (if `getenv("PTEST_SELFTEST_FAIL")` → `PTEST_INT(1, 2)`, else `PTEST_SKIP("set PTEST_SELFTEST_FAIL=1 to exercise a failure")`). Use a prefix-embedded struct to prove the stride mechanism: `typedef struct { struct PTEST_CASE tc; const char *payload; } MY_CASE;` and one case that reads `tp->payload`.

- [ ] **Step 2: Run it to verify it fails**

Run: `cd postfix-3.11.8/src/testing && make ptest_test`
Expected: compile error, `PTEST_MAIN` undefined.

- [ ] **Step 3: Implement `ptest.h`/`ptest.c`**

Requirements:
- `PTEST_MAIN(cases)` instantiates `int main(int argc, char **argv)` calling `ptest_run(argc, argv, (const struct PTEST_CASE *)(cases), sizeof((cases)[0]), sizeof(cases)/sizeof((cases)[0]) - 1)`.
- `ptest_run` iterates by stride, stopping at a NULL `label` or after `count`; prints `TAP version 13`, `1..<count>`, then per case: optional `setup()`, then `fork()`; in the child run `action(base + i*stride)`, run `teardown()`, write diagnostics to a pipe (fd 4), `_exit(failures != 0)`; in the parent `waitpid`, read the pipe, print `ok N - label` or `not ok N - label` with `# ` diagnostics, then `# PASS=n FAIL=m SKIP=k` on stderr and `exit(fail != 0)`.
- Assertions increment a file-static counter and write `file:line: <expr>: want 'x', got 'y'` to the diagnostics fd; `NULL` renders as `NULL`, and `PTEST_STR` treats `NULL` and `""` as different.
- `PTEST_SKIP` marks the case skipped: `ok N - label # SKIP <reason>`, not counted as pass or fail.
- Support `--list` (print labels) and `--filter REGEX`.
- Honour `-Wmissing-prototypes`: every non-static function is declared in `ptest.h`.

- [ ] **Step 4: Verify pass and fail paths**

```bash
cd postfix-3.11.8/src/testing && make ptest_test && ./ptest_test; echo "exit=$?"   # ok×3, exit=0
PTEST_SELFTEST_FAIL=1 ./ptest_test; echo "exit=$?"                                  # not ok 3 …, exit=1
./ptest_test --list | wc -l                                                         # 3
./ptest_test --filter 'str' | grep -c '^ok'                                        # 1
```

- [ ] **Step 5: Commit**

```bash
git add postfix-3.11.8/src/testing/ptest.h postfix-3.11.8/src/testing/ptest.c postfix-3.11.8/src/testing/ptest_test.c postfix-3.11.8/src/testing/Makefile.in postfix-3.11.8/tests/overrides.tsv
git commit -m "tests: add ptest driver with fork isolation and assertions"
```

---

### Task 11: `ptest` — argv, message capture, expected fatal, mock reset

**Files:**
- Modify: `postfix-3.11.8/src/testing/ptest.h`, `postfix-3.11.8/src/testing/ptest.c`
- Modify: `postfix-3.11.8/src/testing/mock_open_as.c`, `postfix-3.11.8/src/testing/mock_spawn_command.c`
- Modify: `postfix-3.11.8/src/testing/ptest_test.c`

**Interfaces:**
- Produces:

```c
typedef struct { ssize_t argc; char *argv[PTEST_ARGV_MAX]; } PTEST_WANT_ARGV;
void ptest_assert_argv(const char *file, int line, const char *expr,
                       const PTEST_WANT_ARGV *want, const ARGV *got);
void ptest_assert_msg(const char *file, int line, const char *expr,
                      int mode, MSG_CAPTURE *capture, const char *want);
void ptest_expect_fatal(const char *file, int line, const char *expr,
                        void (*fn)(void), const char *want_msg);
int  ptest_expect_fatal_status(void);
#define PTEST_ARGV(want, got)          ptest_assert_argv(__FILE__, __LINE__, #got, (want), (got))
#define PTEST_MSG_EXACT(cap, want)     ptest_assert_msg(__FILE__, __LINE__, #cap, PTEST_MSG_MODE_EXACT, (cap), (want))
#define PTEST_MSG_SUBSTR(cap, want)    ptest_assert_msg(__FILE__, __LINE__, #cap, PTEST_MSG_MODE_SUBSTR, (cap), (want))
#define PTEST_MSG_NONE(cap)            ptest_assert_msg(__FILE__, __LINE__, #cap, PTEST_MSG_MODE_NONE, (cap), (char *) 0)
#define PTEST_EXPECT_FATAL(fn, want)   ptest_expect_fatal(__FILE__, __LINE__, #fn, (fn), (want))
void ptest_mocks_reset(void);
```

- [ ] **Step 1: Write the failing tests**

Add to `ptest_test.c`: `argv_passes` (compares `argv_split("a b", " ")` against a `PTEST_WANT_ARGV`), `msg_substr_passes` (captures a `msg_warn` and asserts substring), `fatal_fatal_passes` (`PTEST_EXPECT_FATAL(fatal_helper, "boom")` where the helper calls `msg_fatal("boom")`), `fatal_panic_passes` (helper calls `msg_panic("boom")`, expected SIGABRT).

- [ ] **Step 2: Run to verify it fails**

Run: `cd postfix-3.11.8/src/testing && make ptest_test`
Expected: undefined references to the new functions.

- [ ] **Step 3: Implement**

Requirements:
- `ptest_assert_argv` compares `argc` then each element with `PTEST_STR` semantics; on mismatch reports the index and both values (do not repeat the historical want/got swap).
- `ptest_assert_msg` reads the capture with `msg_capt_expose`; `EXACT` uses `strcmp`, `SUBSTR` uses `strstr`, `NONE` requires an empty string; report the actual text.
- `ptest_expect_fatal` forks, redirects the child's stderr to a pipe, calls `fn()`, and accepts `WIFEXITED && WEXITSTATUS == 1` or `WIFSIGNALED && WTERMSIG == SIGABRT`; matches `want_msg` as a substring of the captured text; records the observed disposition for `ptest_expect_fatal_status()`.
- `ptest_run` calls `ptest_mocks_reset()` between cases; add the missing `teardown_mock_open_as()`/`teardown_mock_spawn_command()` and call them from it.

- [ ] **Step 4: Verify**

```bash
cd postfix-3.11.8/src/testing && make ptest_test && ./ptest_test; echo "exit=$?"   # all ok, exit 0
```

- [ ] **Step 5: Commit**

```bash
git add postfix-3.11.8/src/testing
git commit -m "tests: add ptest argv, message-capture and expected-fatal assertions"
```

---

### Task 12: Migrate `nbdb_process_test.c`

**Files:**
- Modify: `postfix-3.11.8/src/nbdb_reindexd/nbdb_process_test.c`
- Modify: `postfix-3.11.8/src/nbdb_reindexd/Makefile.in`
- Modify: `postfix-3.11.8/tests/overrides.tsv`

**Interfaces:**
- Consumes: `ptest.h` from Tasks 10–11.
- Produces: the reference migration; a `%_test:` pattern rule in that directory.

- [ ] **Step 1: Record the baseline**

```bash
cd postfix-3.11.8/src/nbdb_reindexd && ./nbdb_process_test 2>&1 | tail -3   # PASS=8 FAIL=0
```
Copy the eight case labels into the task notes; they must survive the migration unchanged.

- [ ] **Step 2: Write the failing test**

Replace the local driver with `PTEST_MAIN(test_cases)`, convert `match_*` calls to `PTEST_*`, keep the four mock families and the conditional `nbdb_level` activation inside the case bodies. Add `struct PTEST_CASE tc;` as the first member of the file's case struct and access per-case data through it.

- [ ] **Step 3: Run to verify it fails, then implement**

Run: `make nbdb_process_test` → expected: compile errors for the removed helpers (this is the failing state). Then convert each case until it compiles and runs.

- [ ] **Step 4: Verify the same verdict and TAP**

```bash
make -C src/nbdb_reindexd nbdb_process_test
./src/nbdb_reindexd/nbdb_process_test | head -3      # TAP version 13 / 1..8 / ok 1 - <first label>
./src/nbdb_reindexd/nbdb_process_test >/dev/null; echo "exit=$?"   # 0
```
Confirm the eight labels match Step 1 exactly.

- [ ] **Step 5: Make it a `protocol=tap` target**

Add `protocol=tap` for `src/nbdb_reindexd/nbdb_process_test` in `tests/overrides.tsv`, regenerate (`tests/mkmanifest`), and confirm the runner passes the TAP through unchanged:

```bash
tests/run --filter 'src/nbdb_reindexd/nbdb_process_test'   # ok 1 … ok 8, no wrapper line
```

- [ ] **Step 6: Commit**

```bash
git add postfix-3.11.8/src/nbdb_reindexd postfix-3.11.8/tests/overrides.tsv postfix-3.11.8/tests/manifest.tsv
git commit -m "tests: migrate nbdb_process_test to ptest"
```

---

### Task 13: Migrate `nbdb_redirect_test.c`, `hash_fnv_test.c`, `hex_code.c`; pattern rule

**Files:**
- Modify: `postfix-3.11.8/src/global/nbdb_redirect_test.c`
- Modify: `postfix-3.11.8/src/util/hash_fnv_test.c`
- Modify: `postfix-3.11.8/src/util/hex_code.c`
- Modify: `postfix-3.11.8/src/global/Makefile.in`, `postfix-3.11.8/src/util/Makefile.in`
- Modify: `postfix-3.11.8/tests/overrides.tsv`

**Interfaces:**
- Consumes: `ptest.h`.
- Produces: `%_test: %_test.o $(TESTLIB)` → `$(CC) $(CFLAGS) -o $@ $@.o $(TESTLIB) $(LIB) $(LIBS) $(SYSLIBS)` in both directories; `protocol=tap` rows for three targets.

- [ ] **Step 1: Record the baselines**

```bash
cd postfix-3.11.8
./src/global/nbdb_redirect_test 2>&1 | tail -2      # PASS=6 FAIL=0 (or current known state)
printf 'abc\n1.2.3.4\n' | ./src/util/hex_code       # capture output
./src/util/hash_fnv_test; echo "exit=$?"
```

- [ ] **Step 2: Migrate `hash_fnv_test.c` first (smallest, per-case data in `tp`)**

Convert its five cases to `PTEST_MAIN`, keeping `tp->str`/`tp->hval` access through the prefix struct. Run: `make -C src/util hash_fnv_test && ./src/util/hash_fnv_test; echo "exit=$?"` → 5 ok, exit 0, same hashes as Step 1.

- [ ] **Step 3: Migrate `hex_code.c`'s `#ifdef TEST` main**

Replace the `#ifdef TEST` block with a `PTEST_MAIN` table; the module is compiled normally (no `-DTEST`), so remove `-DTEST` from its rule and delete the `mv $@.o junk` dance for that target. Verify the same output as Step 1 for the same input.

- [ ] **Step 4: Migrate `nbdb_redirect_test.c` (mocks + msg_capture + expected fatal)**

Convert the six cases, keeping mocks armed per case. Replace the `TODO(wietse)` comment about verifying `msg_fatal` with two cases using `PTEST_EXPECT_FATAL` where the audit showed `msg_fatal` is reached (`dict_open` mapping error). Verify:

```bash
make -C src/global nbdb_redirect_test && ./src/global/nbdb_redirect_test | grep -c '^ok'   # 6 or 8 with the new fatal cases
./src/global/nbdb_redirect_test >/dev/null; echo "exit=$?"                                  # 0
```

- [ ] **Step 5: Add the pattern rule and remove the bespoke rules**

In `src/global/Makefile.in` and `src/util/Makefile.in` add the `%_test` pattern rule; delete the now-redundant explicit rules for the three migrated targets. Verify the build still works from clean:

```bash
rm -f src/global/nbdb_redirect_test src/util/hash_fnv_test src/util/hex_code
make -C src/global nbdb_redirect_test && make -C src/util hash_fnv_test hex_code
```

- [ ] **Step 6: Verify polarity is preserved (Review Focus 5)**

For each migrated file, break one assertion on purpose (`PTEST_INT(1, 2)`), run it, confirm `not ok` and exit 1, then revert. Confirm the suite-level summary still says `FAIL=` only when a case truly fails.

- [ ] **Step 7: Update overrides, regenerate, run the suite**

```bash
cd postfix-3.11.8
# add protocol=tap rows for src/global/nbdb_redirect_test, src/util/hash_fnv_test, src/util/hex_code
tests/mkmanifest && tests/run --filter 'src/util/*' --filter 'src/global/nbdb*'
```

- [ ] **Step 8: Commit**

```bash
git add postfix-3.11.8/src/global postfix-3.11.8/src/util postfix-3.11.8/tests/overrides.tsv postfix-3.11.8/tests/manifest.tsv
git commit -m "tests: migrate three unit programs to ptest and add pattern rule"
```

---

### Task 14: Backlog, remaining docs, first full green run

**Files:**
- Create: `postfix-3.11.8/tests/KNOWN-ISSUES.md`
- Modify: `postfix-3.11.8/tests/README.md`, `postfix-3.11.8/TESTING`

**Interfaces:**
- Consumes: `tests/run --emit-baseline` output.
- Produces: the honest baseline that makes `make check` exit 0 on an unmodified tree.

- [ ] **Step 1: Produce the baseline in the environment that enforces it**

Dispatch the `baseline` CI job from Task 9 (or run on the pinned Ubuntu image locally) for `shared` and `static`, collect the TSV rows, and write `tests/known-issues.tsv` grouped by reason.

- [ ] **Step 2: Verify `make check` is green and honest**

```bash
cd postfix-3.11.8 && make check JOBS=8; echo "exit=$?"     # exit=0
grep '^SUMMARY' <(make check JOBS=8 2>&1)                  # known-broken > 0, failed = 0, skipped > 0
tests/mkmanifest --check; echo "exit=$?"                    # exit=0
```

- [ ] **Step 3: Verify it still catches a real regression (Review Focus 3)**

```bash
# temporarily break a passing target
sed -i.bak 's/hello/HELLO/' src/util/valid_hostname.in
make check TESTS='src/util/valid_hostname_test'; echo "exit=$?"    # exit=1
mv src/util/valid_hostname.in.bak src/util/valid_hostname.in
```

- [ ] **Step 4: Write `tests/KNOWN-ISSUES.md`**

One section per failure class, each listing the targets, the measured evidence (log excerpt), the platform/config, and the follow-up (e.g. "segfault in mail_addr_find_test — real bug", "glibc golden files — regenerate on Linux or make comparison locale-independent", "22 DNS targets — make hermetic"). Include the migration backlog for the 24 remaining unit programs, hardest last (`haproxy_srvr_test.c`, `smtpd_peer_test.c`), and the do-not-migrate list (`stream_test.c`, `dict_test.c`, the bounce tester, `postscreen_tests.c`).

- [ ] **Step 5: Final full run and commit**

```bash
cd postfix-3.11.8 && make check JOBS=8 >/dev/null; echo "exit=$?"   # 0
git add postfix-3.11.8/tests/KNOWN-ISSUES.md postfix-3.11.8/tests/README.md postfix-3.11.8/TESTING postfix-3.11.8/tests/known-issues.tsv
git commit -m "tests: record measured baseline and known issues"
```

---

## Self-Review

**Spec coverage:** §8.1 files → Tasks 1,2,7,14; §8.2 manifest → Task 1; §8.3 execution/pre-flight → Tasks 3,4,5; §8.4 TAP → Tasks 2,3; §8.5 quarantine/capabilities → Tasks 5,6,14; §8.6 bless → Task 7; §8.7 CLI → Tasks 2–7; §8.8 wiring → Task 8; §9 layer B → Tasks 10–13; §10 CI → Task 9; §11 hygiene → Task 1; §12 acceptance 1–11 map to Tasks 3 (1,4), 4 (2,5), 3 (3), 1 (6), 6 (7,8), 7 (9), 12/13 (10), 8/14 (11).

**Gaps found and fixed:** the spec's `--emit-baseline` had no task → added to Task 6/9/14. The spec's mock-teardown requirement had no owner → Task 11. The `tests/README.md` documentation was split across Tasks 8 and 14 → both now name what they write.

**Type consistency:** `ptest_run(int, char **, const struct PTEST_CASE *, size_t, size_t)` used identically in Tasks 10 and 12–13. `PTEST_WANT_ARGV` and `MSG_CAPTURE` signatures match `src/testing/msg_capture.h` and `argv.h` as they exist. `classify_status` and `write_junit` are named once, in the tasks that define them.

**Review Focus:** vanished target → Task 1 Step 5; hang → Task 3 Step 4; crash → Task 3 Step 4 and Task 14 Step 3; blessing the wrong thing → Task 7 Step 4; inverted migration → Task 13 Step 6 and CI asserting `PASS=n FAIL=m` (Task 8/9).
