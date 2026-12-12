/*++
/* NAME
/*	hash_fnv_test 1t
/* SUMMARY
/*	hash_fnv() unit test
/* SYNOPSIS
/*	hash_fnv_test [--list] [--filter REGEX]
/* DESCRIPTION
/*	Verifies the known hash values for a fixed set of strings, and that
/*	hash_fnvz() is hash_fnv() with strlen().  The hash is unseeded, so the
/*	values are reproducible.
/* LICENSE
/* .ad
/* .fi
/*	The Secure Mailer license must be distributed with this software.
/* AUTHOR(S)
/*	Wietse Venema
/*	porcupine.org
/*--*/

 /*
  * System library.
  */
#include <sys_defs.h>
#include <stdlib.h>
#include <string.h>

 /*
  * Utility library.
  */
#include <hash_fnv.h>
#include <msg.h>
#include <ptest.h>

 /*
  * Per-case data: one known (string, hash) pair.
  */
typedef struct {
    PTEST_CASE base;
    const char *str;
    HASH_FNV_T want;
} HASH_CASE;

/* setup - force an unseeded hash, so the expected values are reproducible */

static void setup_unseeded(void)
{
    if (putenv("NORANDOMIZE=") != 0)
	msg_fatal("putenv(\"NORANDOMIZE=\"): %m");
}

static int case_known_value(const PTEST_CASE *tp)
{
    const HASH_CASE *cp = (const HASH_CASE *) tp;

    PTEST_UINT(cp->want, hash_fnvz(cp->str));
    return (0);
}

static int case_fnvz_is_fnv(const PTEST_CASE *tp)
{
    const char *strval = "foobar";

    PTEST_UINT(hash_fnv(strval, strlen(strval)), hash_fnvz(strval));
    return (0);
}

static int case_no_strict_fnv1a(const PTEST_CASE *tp)
{
#ifdef STRICT_FNV1A
    PTEST_FAIL("this test requires no STRICT_FNV1A");
#endif
    PTEST_INT(1, 1);
    return (0);
}

static const HASH_CASE test_cases[] = {
#ifdef USE_FNV_32BIT
    {.base = {.label = "hash_fnvz(overdeeply)",
	      .action = case_known_value, .setup = setup_unseeded},
     .str = "overdeeply", .want = 0x1c00fc06UL},
    {.base = {.label = "hash_fnvz(undescript)",
	      .action = case_known_value, .setup = setup_unseeded},
     .str = "undescript", .want = 0x1c00fc06UL},
    {.base = {.label = "hash_fnvz(fanfold)",
	      .action = case_known_value, .setup = setup_unseeded},
     .str = "fanfold", .want = 0x1e1e52a4UL},
    {.base = {.label = "hash_fnvz(phrensied)",
	      .action = case_known_value, .setup = setup_unseeded},
     .str = "phrensied", .want = 0x1e1e52a4UL},
#else
    {.base = {.label = "hash_fnvz(overdeeply)",
	      .action = case_known_value, .setup = setup_unseeded},
     .str = "overdeeply", .want = 0xda19999ec0bda706ULL},
    {.base = {.label = "hash_fnvz(undescript)",
	      .action = case_known_value, .setup = setup_unseeded},
     .str = "undescript", .want = 0xd7b9e43f26396a66ULL},
    {.base = {.label = "hash_fnvz(fanfold)",
	      .action = case_known_value, .setup = setup_unseeded},
     .str = "fanfold", .want = 0xa50c585d385a2604ULL},
    {.base = {.label = "hash_fnvz(phrensied)",
	      .action = case_known_value, .setup = setup_unseeded},
     .str = "phrensied", .want = 0x1ec3ef9bb2b734a4ULL},
#endif
    {.base = {.label = "hash_fnvz(foobar) == hash_fnv(foobar, 6)",
	      .action = case_fnvz_is_fnv, .setup = setup_unseeded}},
    {.base = {.label = "no_strict_fnv1a", .action = case_no_strict_fnv1a}},
    {.base = {0}},
};

PTEST_MAIN(test_cases);
