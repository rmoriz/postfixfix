# Known issues — measured baseline and backlog

Every entry here is also a row in `tests/known-issues.tsv`, so `make check`
stays green on an unmodified tree. Nothing here is hidden: the rows carry the
date they were measured and the reason class, and a row whose test starts
passing shows up as `XPASS`.

Baselines measured 2026-12-11:

| platform | config | targets | ok | known-broken | skipped |
|---|---|---|---|---|---|
| macOS 26 / arm64 / clang 21 | shared | 378 | 292 | 62 | 24 |
| macOS 26 / arm64 / clang 21 | static | 378 | 303 | 46 | 29 |
| Ubuntu 24.04 (non-root) | shared | 378 | 337 | 15 | 26 |
| Ubuntu 24.04 (non-root) | static | 378 | 331 | 16 | 31 |

The macOS rows were measured locally on both configurations (46 rows apply to
both, 16 only to shared).

Two things that used to inflate this list are now understood and are **not**
Postfix defects:

- **Timezone.** 59 macOS targets were failing only because the golden files
  render queue-file timestamps in `EST5EDT` and the suite was comparing them
  against the developer's local zone (`CET` here). `tests/run` pins `TZ` for the
  run now (`TEST_TZ` overrides it), which took macOS from 121 rows to 62 without
  touching a single expectation.
- **A duplicate uid on this machine.** 19 of the remaining rows fail with
  `parameter mail_owner: user postfix has the same user ID 27 as user
  _postfix`. macOS already has `_postfix` with uid 27, and the local `postfix`
  user got the same one; Postfix refuses that configuration. This is the
  developer machine's user database, not the tree, and it does not reproduce in
  CI.

- **No `/etc/postfix/main.cf`.** About 100 Linux targets failed only because the
  container had neither that file nor the `postfix`/`postdrop` accounts it
  names, so `postcat` and friends exited before doing anything. The CI jobs now
  create the accounts and a three-line `main.cf`, which took Linux from 125
  rows to 25 without changing a test. The Linux rows were measured in an `ubuntu:24.04`
container as a non-root user, which is what the CI runner does; the CI
`baseline` job regenerates them on the pinned image.

An unlisted failure is a real failure. To re-measure:

```sh
tests/run --emit-baseline
```

## Crashes — real defects, 22 targets

These are not golden-file drift. The test binary dies; `tests/run` reports the
signal and keeps going.

| target | signal | first thing to look at |
|---|---|---|
| `src/global/mail_addr_find_test`, `mail_addr_map_test` | SIGSEGV | address rewriting with `external:` forms |
| `src/global/mail_addr_crunch_test`, `maps_test`, `namadr_list_test`, `resolve_local_test` | SIGABRT | asserts in the same area; run under lldb |
| `src/postcat/*_test` (8 targets) | SIGABRT | `postcat` aborts reading the test queue files on macOS |
| `src/postalias/fail_test`, `mode_conflict_test`, `src/postmap/fail_test`, `mode_conflict_test` | SIGABRT | expected-error paths; probably `msg_fatal` handling |
| `src/util/timecmp_test` | SIGABRT | `assert(timecmp(now + 10, now) > 0)` fails |
| `src/util/dict_debug_test`, `dict_utf8_test` | SIGABRT | dictionary map behaviour |
| `src/smtp/smtp_map11_test` | SIGSEGV | transport map lookup |

`src/cleanup` is no longer in this list: its 59 rows were the timezone
artifact described above.

## Golden output differs on macOS — 8 targets

`src/cleanup` (59), `src/postcat` (partly the abort above), `src/bounce`,
`src/postmap`, `src/proxymap`, and a few in `src/util` and `src/smtpd`.

The `.ref` files were produced on glibc. The known offenders are UTF-8
casefolding and locale-dependent formatting (`casefold_test`,
`strcasecmp_utf8_test`, `unescape_test`, `byte_mask_test2`, `fold_addr_test`),
queue-file rendering, and timezone. Two ways out, in order of preference:

1. Make the comparison locale-independent (set `LC_ALL=C` in the recipe, or
   compare canonicalized output), which fixes the class for every platform.
2. Regenerate the `.ref` on macOS, which makes the suite green here and wrong
   on Linux — do not do this.

The Linux leg in CI is the authority for these.

## Test fails on macOS — 13 targets


`src/postalias/test1..2`, `src/postmap/test1..2`, `file_test`, `quote_test`,
`src/bounce/template_test`, `obs_template_test`, `2template_test`,
`src/global/test_dict_sqlite` (needs sqlite), `test_pol_stats`,
`test_nbdb_surrogate`, `src/smtp/test_smtp_{tls,reqtls}_policy`,
`src/smtpd/test_smtpd_peer`, `src/tls/tls_{certkey,dane}_tests`,
`src/trivial-rewrite/transport_test`, `src/util/midna_domain_test`,
`test_ossl_digest`.

Several are configuration-dependent rather than broken: `test_dict_sqlite`
needs the sqlite map, `test_ossl_digest` needs `USE_TLS`, the TLS suites need
generated fixtures. These should move to `requires` probes rather than stay
quarantined; that is the first cleanup pass.

## Capability skips — 24 targets, working as intended

`requires network` (the 21 DNS/DNSBL targets) and `requires shared` under a
static build (the 5 mock-dependent programs). Run the DNS ones explicitly with
`tests/run --network`; they are non-hermetic and query real resolvers, including
Spamhaus for `dnsbl_*`.

## Linux

The Linux list used to be dominated by two environment problems that are now
fixed rather than quarantined: recipes that run a shared-library binary without
`$(SHLIB_ENV)` (the loader failed with exit 127 before the test ran), and a
missing `/etc/postfix/main.cf` plus the accounts it names (about 100 targets).
With both supplied, Linux is down to 25 rows.

What is left is a genuine short list: the two address-rewriting segfaults, the
`smtp_map11_test` segfault, a handful of golden files that differ from the
glibc expectations, and a few configuration-dependent tests.

## Backlog

1. Fix the `postcat` abort; re-measure — likely removes most of the 59
   `src/cleanup` rows.
2. Fix the 22 crashes; several look like one root cause in address-rewriting
   asserts.
3. Make golden comparisons locale-independent instead of quarantining them.
4. Move configuration-dependent tests (`sqlite`, `USE_TLS`, TLS fixtures) from
   `known-issues.tsv` to `requires` probes.
5. Migrate the remaining unit programs to `ptest`. Already migrated:
   `util/hash_fnv_test.c`, `util/hex_code.c`, `global/nbdb_redirect_test.c`,
   `nbdb_reindexd/nbdb_process_test.c`, plus `testing/ptest_test.c` itself.
   Easiest first for the rest:
   `src/util/{hex_code_test,binhash_test,htable_test,base32_code_test,timecmp_test}`,
   then `src/global`, then the hard ones last — `src/global/haproxy_srvr_test.c`
   (70 runtime-generated cases, in-place table mutation) and
   `src/smtpd/smtpd_peer_test.c` (four loops, no case table).
   Do **not** migrate `src/util/stream_test.c`, `src/util/dict_test.c`
   (interactive), the `src/bounce/*_tester.c` positional-arg driver, or
   `src/postscreen/postscreen_tests.c` (production code despite the name).
6. Linux baseline: the committed rows are the macOS measurement. The CI
   `baseline` job produces the Linux rows on the pinned image.
