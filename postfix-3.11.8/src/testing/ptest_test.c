/*++
/* NAME
/*	ptest_test 1
/* SUMMARY
/*	self-test for the ptest driver
/* SYNOPSIS
/*	ptest_test [--list] [--filter REGEX]
/* DESCRIPTION
/*	Exercises every ptest feature that the driver itself depends on:
/*	prefix-embedded case data, the assertion macros, ARGV comparison, log
/*	capture, expected fatal, and skip.
/*
/*	Two cases stay green in normal runs and are driven by the environment
/*	so that the failing paths are testable too:
/* .IP PTEST_SELFTEST_FAIL
/*	Set to 1 to make "negative_selftest" fail, which proves that a failing
/*	assertion produces "not ok" and a non-zero exit status.
/* .IP PTEST_SELFTEST_SKIP
/*	Set to 1 to run "skipped_selftest" instead of skipping it.
/* LICENSE
/* .ad
/* .fi
/*	The Secure Mailer license must be distributed with this software.
/* AUTHOR(S)
/*	Postfix test harness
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
#include <argv.h>
#include <msg.h>
#include <msg_capture.h>
#include <msg_vstream.h>
#include <ptest.h>

 /*
  * A case table with per-case data embedded after the common prefix.  The
  * driver passes sizeof(MY_CASE) as the stride, so the payload is readable
  * through the pointer it hands to the action.
  */
typedef struct {
    PTEST_CASE base;
    const char *payload;
    int     want_len;
} MY_CASE;

static int case_int_passes(const PTEST_CASE *tp)
{
    PTEST_INT(2, 1 + 1);
    PTEST_UINT(7, 7);
    PTEST_BOOL(1, 1);
    PTEST_PTR(0, 0);
    return (0);
}

static int case_str_passes(const PTEST_CASE *tp)
{
    PTEST_STR("alpha", "alpha");
    PTEST_STR_SUBSTR("alphabet", "pha");
    PTEST_MEM("abc", "abc", 3);
    return (0);
}

static int case_prefix_payload(const PTEST_CASE *tp)
{
    const MY_CASE *mp = (const MY_CASE *) tp;

    PTEST_STR("hello", mp->payload);
    PTEST_INT(mp->want_len, (int) strlen(mp->payload));
    return (0);
}

static int case_argv_passes(const PTEST_CASE *tp)
{
    ARGV   *got = argv_split("one two three", " ");
    static const char *want_argv[] = {"one", "two", "three"};
    PTEST_WANT_ARGV want;

    want.argc = 3;
    want.argv[0] = want_argv[0];
    want.argv[1] = want_argv[1];
    want.argv[2] = want_argv[2];
    PTEST_ARGV(&want, got);
    argv_free(got);
    return (0);
}

static int case_msg_substr_passes(const PTEST_CASE *tp)
{
    MSG_CAPTURE *cap = msg_capt_create(100);

    msg_capt_start(cap);
    msg_warn("the needle is in this haystack");
    msg_capt_stop(cap);
    PTEST_MSG_SUBSTR(cap, "needle");
    msg_capt_free(cap);
    return (0);
}

static void fatal_helper(void)
{
    msg_fatal("boom from msg_fatal");
}

static void panic_helper(void)
{
    msg_panic("boom from msg_panic");
}

static int case_msg_fatal_passes(const PTEST_CASE *tp)
{
    PTEST_EXPECT_FATAL(fatal_helper, "boom from msg_fatal");
    PTEST_INT(0, ptest_expect_fatal_status());
    return (0);
}

static int case_msg_panic_passes(const PTEST_CASE *tp)
{
    PTEST_EXPECT_FATAL(panic_helper, "boom from msg_panic");
    PTEST_INT(1, ptest_expect_fatal_status());
    return (0);
}

static int case_skipped_selftest(const PTEST_CASE *tp)
{
    if (getenv("PTEST_SELFTEST_SKIP") == 0) {
	PTEST_SKIP("set PTEST_SELFTEST_SKIP=1 to run this case");
	return (0);
    }
    PTEST_INT(1, 1);
    return (0);
}

static int case_negative_selftest(const PTEST_CASE *tp)
{
    if (getenv("PTEST_SELFTEST_FAIL") == 0) {
	PTEST_SKIP("set PTEST_SELFTEST_FAIL=1 to exercise a failing assertion");
	return (0);
    }
    PTEST_INT(1, 2);
    return (0);
}

static const MY_CASE test_cases[] = {
    {.base = {.label = "int_passes", .action = case_int_passes}},
    {.base = {.label = "str_passes", .action = case_str_passes}},
    {.base = {.label = "prefix_payload", .action = case_prefix_payload},
     .payload = "hello", .want_len = 5},
    {.base = {.label = "argv_passes", .action = case_argv_passes}},
    {.base = {.label = "msg_substr_passes", .action = case_msg_substr_passes}},
    {.base = {.label = "msg_fatal_passes", .action = case_msg_fatal_passes}},
    {.base = {.label = "msg_panic_passes", .action = case_msg_panic_passes}},
    {.base = {.label = "skipped_selftest", .action = case_skipped_selftest}},
    {.base = {.label = "negative_selftest", .action = case_negative_selftest}},
    {.base = {0}},
};

PTEST_MAIN(test_cases);
