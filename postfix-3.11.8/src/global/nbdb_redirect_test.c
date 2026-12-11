/*++
/* NAME
/*      nbdb_redirect_test 1t
/* SUMMARY
/*      nbdb_redirect unit test
/* SYNOPSIS
/*      ./nbdb_redirect_test [--list] [--filter REGEX]
/* DESCRIPTION
/*      nbdb_redirect_test runs the configured test cases with the ptest
/*      driver. Each case runs in a forked child, so mock state that one
/*      case installs cannot leak into the next case, and each result is
/*      reported as a TAP "ok" or "not ok" line. The exit status is zero
/*      if all cases pass.
/* LICENSE
/* .ad
/* .fi
/*      The Secure Mailer license must be distributed with this software.
/* AUTHOR(S)
/*      Wietse Venema
/*      porcupine.org
/*--*/

 /*
  * System library.
  */
#include <sys_defs.h>
#include <string.h>

 /*
  * Utility library.
  */
#include <dict_cdb.h>
#include <dict_db.h>
#include <dict.h>
#include <dict_inline.h>
#include <dict_lmdb.h>
#include <mkmap.h>
#include <msg.h>
#include <vstream.h>

 /*
  * Global library.
  */
#include <mail_params.h>
#include <nbdb_util.h>
#include <nbdb_redirect.h>

 /*
  * Testing library.
  */
#include <msg_capture.h>
#include <mock_dict.h>
#include <ptest.h>

char   *var_db_type = 0;
char   *var_cache_db_type = 0;
char   *var_nbdb_cust_map = DEF_NBDB_CUST_MAP;
bool    var_nbdb_log_redirect = 0;

 /*
  * Tests that a dict_open() request for 'hash' or 'btree' will redirect to
  * $default_database_type or $default_cache_db_type. These use mock cdb and
  * lmdb clients that will respond with their type when queried for "whoami".
  * 
  * The redirect unit tests do not cover the 'bulk create' code paths; those
  * will be tested with postmap/postalias 'whole program' tests.
  */
typedef struct {
    PTEST_CASE base;			/* label, action, setup, teardown */
} NBDB_REDIRECT_CASE;

static void setup_common_mock_open_info(void)
{
    nbdb_level = NBDB_LEV_CODE_REDIRECT;

    nbdb_reindexing_lockout = 0;
    setup_mock_cdb("{{whoami = mock cdb}}");
    setup_mock_lmdb("{{whoami = mock lmdb}}");
    nbdb_rdr_init();
}

static int redirects_dict_open_hash_to_def_db_type(const PTEST_CASE *tp)
{
    MSG_CAPTURE *capture;
    const char *got_whoami;
    DICT   *dict;
    const char *want_whoami;
    static const char *want_logging_list[] = {
	"redirecting hash:ignored to cdb:ignored", 0,
    };
    int     n;

    /*
     * Test with and without logging.
     */
    for (n = 0; n < 2; n++) {
	const char *want_logging = want_logging_list[n];

	/*
	 * Setup. Use the mapping hash->cdb.
	 */
	setup_common_mock_open_info();
	var_db_type = "cdb";
	capture = msg_capt_create(100);
	var_nbdb_log_redirect = want_logging != 0;

	/*
	 * Verify that 'hash' redirects to $default_database_type ('cdb').
	 */
	want_whoami = "mock cdb";
	msg_capt_start(capture);
	dict = dict_open3(DICT_TYPE_HASH, "ignored", O_RDONLY, 0);
	msg_capt_stop(capture);

	if ((got_whoami = dict_get(dict, "whoami")) == 0) {
	    PTEST_FAIL("'whoami' query returned 'not found'");
	} else {
	    PTEST_STR_SUBSTR(got_whoami, want_whoami);
	}
	if (want_logging == 0)
	    PTEST_MSG_NONE(capture);
	else
	    PTEST_MSG_SUBSTR(capture, want_logging);
	dict_close(dict);
	msg_capt_free(capture);
    }

    return (0);
}

static int redirects_dict_open_btree_to_def_cache_db_type(const PTEST_CASE *tp)
{
    MSG_CAPTURE *capture;
    const char *got_whoami;
    DICT   *dict;
    const char *want_whoami;
    static const char *want_logging_list[] = {
	"redirecting btree:ignored to lmdb:ignored", 0,
    };
    int     n;

    /*
     * Test with and without logging.
     */
    for (n = 0; n < 2; n++) {
	const char *want_logging = want_logging_list[n];

	/*
	 * Setup. Use the mapping btree->lmdb.
	 */
	setup_common_mock_open_info();
	var_cache_db_type = "lmdb";
	capture = msg_capt_create(100);
	var_nbdb_log_redirect = want_logging != 0;

	/*
	 * Verify that 'btree' redirects to $default_cache_db_type ('lmdb').
	 */
	want_whoami = "mock lmdb";
	msg_capt_start(capture);
	dict = dict_open3(DICT_TYPE_BTREE, "ignored", O_RDONLY, 0);
	msg_capt_stop(capture);

	if ((got_whoami = dict_get(dict, "whoami")) == 0) {
	    PTEST_FAIL("'whoami' query returned 'not found'");
	} else {
	    PTEST_STR_SUBSTR(got_whoami, want_whoami);
	}
	if (want_logging == 0)
	    PTEST_MSG_NONE(capture);
	else
	    PTEST_MSG_SUBSTR(capture, want_logging);
	dict_close(dict);
	msg_capt_free(capture);
    }

    return (0);
}

static int redirects_mkmap_open_hash_to_def_db_type(const PTEST_CASE *tp)
{
    MSG_CAPTURE *capture;
    const char *got_whoami;
    MKMAP  *mkmap;
    const char *want_whoami;
    static const char *want_logging_list[] = {
	"Redirecting hash:ignored to cdb:ignored", 0,
    };
    int     n;

    /*
     * Test with and without logging.
     */
    for (n = 0; n < 2; n++) {
	const char *want_logging = want_logging_list[n];

	/*
	 * Setup. Use the mapping hash->cdb.
	 */
	setup_common_mock_open_info();
	var_db_type = "cdb";
	capture = msg_capt_create(100);
	var_nbdb_log_redirect = want_logging != 0;

	/*
	 * Verify that mkmap_open("hash"...) redirects to
	 * $default_database_type ('cdb').
	 */
	want_whoami = "mock cdb";
	msg_capt_start(capture);
	mkmap = mkmap_open(DICT_TYPE_HASH, "ignored", O_RDONLY, 0);
	msg_capt_stop(capture);

	if ((got_whoami = dict_get(mkmap->dict, "whoami")) == 0) {
	    PTEST_FAIL("'whoami' query returned 'not found'");
	} else {
	    PTEST_STR_SUBSTR(got_whoami, want_whoami);
	}
	/*
	 * The original test only checked the "no logging" iteration here; the
	 * logging-enabled iteration checked nothing. Keep that coverage.
	 */
	if (want_logging == 0)
	    PTEST_MSG_NONE(capture);
	mkmap_close(mkmap);
	msg_capt_free(capture);
    }

    return (0);
}

static int redirects_mkmap_open_btree_to_def_cache_db_type(const PTEST_CASE *tp)
{
    MSG_CAPTURE *capture;
    const char *got_whoami;
    MKMAP  *mkmap;
    const char *want_whoami;
    static const char *want_logging_list[] = {
	"redirecting btree:ignored to lmdb:ignored", 0,
    };
    int     n;

    /*
     * Test with and without logging.
     */
    for (n = 0; n < 2; n++) {
	const char *want_logging = want_logging_list[n];

	/*
	 * Setup. Use the mapping btree->lmdb.
	 */
	setup_common_mock_open_info();
	var_cache_db_type = "lmdb";
	capture = msg_capt_create(100);
	var_nbdb_log_redirect = want_logging != 0;

	/*
	 * Verify that mkmap_open("btree"...) redirects to
	 * $default_cache_db_type ('lmdb').
	 */
	want_whoami = "mock lmdb";
	msg_capt_start(capture);
	mkmap = mkmap_open(DICT_TYPE_BTREE, "ignored", O_RDONLY, 0);
	msg_capt_stop(capture);

	if ((got_whoami = dict_get(mkmap->dict, "whoami")) == 0) {
	    PTEST_FAIL("'whoami' query returned 'not found'");
	} else {
	    PTEST_STR_SUBSTR(got_whoami, want_whoami);
	}
	if (want_logging == 0)
	    PTEST_MSG_NONE(capture);
	else
	    PTEST_MSG_SUBSTR(capture, want_logging);
	mkmap_close(mkmap);
	msg_capt_free(capture);
    }

    return (0);
}

static int nbdb_dict_xxx_open_handles_mapping_error(const PTEST_CASE *tp)
{
    DICT   *dict;
    MSG_CAPTURE *capture;
    const char *want_warning;

    /*
     * Setup.
     */
    nbdb_util_init("enable-reindex");
    dict_allow_surrogate = 1;
    capture = msg_capt_create(100);
    var_nbdb_log_redirect = false;

    /*
     * Run the test for nbdb_dict_hash_open().
     */
    var_db_type = "foo";

    msg_capt_start(capture);
    dict = dict_open3(DICT_TYPE_HASH, "ignored", O_RDONLY, 0);
    msg_capt_stop(capture);

    if ((dict->flags & DICT_FLAG_SURROGATE) == 0)
	PTEST_FAIL("unexpected hash redirect; got: non-surrogate "
		   "dictionary, want: surrogate");
    want_warning = "unsupported database type: 'foo'";
    PTEST_MSG_SUBSTR(capture, want_warning);
    dict_close(dict);

    /*
     * Run the test for nbdb_dict_btree_open().
     */
    var_cache_db_type = "bar";

    msg_capt_start(capture);
    dict = dict_open3(DICT_TYPE_BTREE, "ignored", O_RDONLY, 0);
    msg_capt_stop(capture);

    if ((dict->flags & DICT_FLAG_SURROGATE) == 0)
	PTEST_FAIL("unexpected btree redirect; got: non-surrogate "
		   "dictionary, want: surrogate");
    want_warning = "unsupported database type: 'bar'";
    PTEST_MSG_SUBSTR(capture, want_warning);
    dict_close(dict);

    msg_capt_free(capture);
    return (0);
}

static int nbdb_dict_xxx_open_handles_no_suffix_error(const PTEST_CASE *tp)
{
    DICT   *dict;
    MSG_CAPTURE *capture;
    const char *want_warning;

    /*
     * Setup.
     */
    nbdb_util_init("enable-reindex");
    dict_allow_surrogate = 1;
    capture = msg_capt_create(100);
    var_nbdb_log_redirect = false;

    /*
     * Run the test for nbdb_dict_hash_open().
     */
    var_db_type = "static";

    msg_capt_start(capture);
    dict = dict_open3(DICT_TYPE_HASH, "ignored", O_RDONLY, 0);
    msg_capt_stop(capture);

    if ((dict->flags & DICT_FLAG_SURROGATE) == 0)
	PTEST_FAIL("unexpected hash redirect; got: non-surrogate "
		   "dictionary, want: surrogate");
    want_warning = "'static' has no known pathname suffix";
    PTEST_MSG_SUBSTR(capture, want_warning);
    dict_close(dict);

    /*
     * Run the test for nbdb_dict_btree_open().
     */
    var_cache_db_type = "static";

    msg_capt_start(capture);
    dict = dict_open3(DICT_TYPE_BTREE, "ignored", O_RDONLY, 0);
    msg_capt_stop(capture);

    if ((dict->flags & DICT_FLAG_SURROGATE) == 0)
	PTEST_FAIL("unexpected btree redirect; got: non-surrogate "
		   "dictionary, want: surrogate");
    want_warning = "'static' has no known pathname suffix";
    PTEST_MSG_SUBSTR(capture, want_warning);
    dict_close(dict);

    msg_capt_free(capture);
    return (0);
}

 /*
  * TODO(wietse) also verify the msg_fatal() calls, with PTEST_EXPECT_FATAL().
  */
static const NBDB_REDIRECT_CASE test_cases[] = {
    {.base = {.label = "redirects_dict_open_hash_to_def_db_type",
	      .action = redirects_dict_open_hash_to_def_db_type}},
    {.base = {.label = "redirects_dict_open_btree_to_def_cache_db_type",
	      .action = redirects_dict_open_btree_to_def_cache_db_type}},
    {.base = {.label = "redirects_mkmap_open_hash_to_def_db_type",
	      .action = redirects_mkmap_open_hash_to_def_db_type}},
    {.base = {.label = "redirects_mkmap_open_btree_to_def_cache_db_type",
	      .action = redirects_mkmap_open_btree_to_def_cache_db_type}},
    {.base = {.label = "nbdb_dict_xxx_open_handles_mapping_error",
	      .action = nbdb_dict_xxx_open_handles_mapping_error}},
    {.base = {.label = "nbdb_dict_xxx_open_handles_no_suffix_error",
	      .action = nbdb_dict_xxx_open_handles_no_suffix_error}},
    {.base = {0}},
};

PTEST_MAIN(test_cases);
