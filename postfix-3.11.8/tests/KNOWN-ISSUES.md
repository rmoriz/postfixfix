# Known issues — measured baseline and backlog

Every entry here is also a row in `tests/known-issues.tsv`, so `make check`
stays green on an unmodified tree. Nothing here is hidden: the rows carry the
date they were measured and the reason class, and a row whose test starts
passing shows up as `XPASS`.

Baseline: macOS 26 / arm64 / Apple clang 21, 2026-12-11, `shared=yes
dynamicmaps=no` and the default static build. 378 targets, 121 known-broken
(110 fail in both configurations, 11 only in the shared build), 24 skipped by
capability probe, 233 passing.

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

The 59 `src/cleanup/*` failures are output mismatches, but they run `postcat`;
fix the `postcat` abort first and re-measure, because most of them probably
disappear with it.

## Golden output differs on macOS — 86 targets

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

## Test fails on macOS — 20 targets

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
