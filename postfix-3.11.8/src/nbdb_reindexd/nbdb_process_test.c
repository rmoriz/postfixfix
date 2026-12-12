/*++
/* NAME
/*	nbdb_process_test 1t
/* SUMMARY
/*	nbdb_process unit test
/* SYNOPSIS
/*	./nbdb_process_test
/* DESCRIPTION
/*	nbdb_process_test runs each configured test and reports the result
/*	in TAP through the ptest driver. The exit status is zero if all
/*	tests pass.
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
#include <errno.h>
#include <stdlib.h>
#include <string.h>

 /*
  * Utility library.
  */
#include <dict_cdb.h>
#include <dict_lmdb.h>
#include <msg.h>
#include <mock_dict.h>
#include <mock_stat.h>
#include <ptest.h>
#include <vstring.h>

 /*
  * Global library.
  */
#include <allowed_prefix.h>
#include <nbdb_util.h>
#include <mail_params.h>
#include <msg_capture.h>

 /*
  * Testing library.
  */
#include <mock_open_as.h>
#include <mock_spawn_command.h>

 /*
  * Application-specific.
  */
#include <nbdb_index_as.h>
#include <nbdb_process.h>
#include <nbdb_safe.h>

#define STR(x)	vstring_str(x)

 /*
  * Scaffolding for static parameter dependencies.
  */
char   *var_command_dir = DEF_COMMAND_DIR;
char   *var_export_environ = "TZ MAIL_CONFIG LANG";
char   *var_servname = "nbdb_reindexd";
char   *var_db_type = DICT_TYPE_CDB;
char   *var_cache_db_type = DICT_TYPE_LMDB;
char   *var_nbdb_cust_map = DEF_NBDB_CUST_MAP;

 /*
  * Test-dependent configuration parameters.
  */
bool    var_nbdb_enable = 0;

char   *var_nbdb_allow_root_pfxs = DEF_NBDB_ALLOW_ROOT_PFXS;
char   *var_nbdb_allow_user_pfxs = DEF_NBDB_ALLOW_USER_PFXS;

ALLOWED_PREFIX *parsed_allow_root_pfxs;
ALLOWED_PREFIX *parsed_allow_user_pfxs;

 /*
  * Test structure. TODO(wietse) readability problem: there are many test
  * inputs, their values have a lot of overlap, and the tests data are far
  * away from the code that uses it. For readability sake, consider using
  * dedicated test-case functions with test data in local variables.
  */
typedef struct NBDB_PROCESS_TEST_CASE {
    PTEST_CASE base;

    /*
     * Mock dependencies.
     */
    MOCK_STAT_REQ mock_stat_source;
    MOCK_STAT_REQ mock_stat_leg_idx;
    MOCK_STAT_REQ mock_stat_parent;
    MOCK_STAT_REQ mock_stat_slash_path;	/* "/path" */
    MOCK_STAT_REQ mock_stat_slash;	/* "/" */
    MOCK_STAT_REQ mock_stat_new_idx;
    MOCK_OPEN_AS_REQ mock_open;
    MOCK_SPAWN_CMD_REQ mock_spawn;

    /*
     * nbdb_process() inputs and expected outputs.
     */
    struct {
	const char *in_new_type;
	const char *in_source_path;
	int     want_status;
	const char *want_why;
	const char *want_msg;
    }       process;

    /*
     * Configuration parameter settings.
     */
    struct {
	const char *migr_level;
	const char *allow_root_pfxs;
	const char *allow_user_pfxs;
    }       params;
} NBDB_PROCESS_TEST_CASE;

/* test_nbdb_process */

static int test_nbdb_process(const PTEST_CASE *ptp)
{
    const NBDB_PROCESS_TEST_CASE *tp = (const NBDB_PROCESS_TEST_CASE *) ptp;
    MSG_CAPTURE *capture;
    int     got_status;
    VSTRING *got_why;

    nbdb_util_init(tp->params.migr_level);
    setup_mock_cdb("{{x = x}}");
    setup_mock_lmdb("{{x = x}}");
    teardown_mock_stat();
    if (nbdb_level >= NBDB_LEV_CODE_REINDEX) {
	var_nbdb_allow_root_pfxs = (char *) tp->params.allow_root_pfxs;
	var_nbdb_allow_user_pfxs = (char *) tp->params.allow_user_pfxs;

	parsed_allow_root_pfxs = allowed_prefix_create(var_nbdb_allow_root_pfxs);
	parsed_allow_user_pfxs = allowed_prefix_create(var_nbdb_allow_user_pfxs);

	setup_mock_stat(&tp->mock_stat_source);
	setup_mock_stat(&tp->mock_stat_leg_idx);
	setup_mock_stat(&tp->mock_stat_parent);
	setup_mock_stat(&tp->mock_stat_new_idx);
	setup_mock_stat(&tp->mock_stat_slash_path);
	setup_mock_stat(&tp->mock_stat_slash);
	setup_mock_vstream_fopen_as(&tp->mock_open);
	setup_mock_spawn_command(&tp->mock_spawn);
    }
    capture = msg_capt_create(100);
    got_why = vstring_alloc(100);

    msg_capt_start(capture);
    got_status =
	nbdb_process(tp->process.in_new_type, tp->process.in_source_path,
		     got_why);
    msg_capt_stop(capture);

    if (tp->process.want_why == 0)
	PTEST_STR("", STR(got_why));
    if (tp->process.want_msg == 0)
	PTEST_MSG_NONE(capture);
    else
	PTEST_MSG_SUBSTR(capture, tp->process.want_msg);
    PTEST_INT(tp->process.want_status, got_status);
    if (got_status == tp->process.want_status && got_status != 0)
	PTEST_STR_SUBSTR(STR(got_why), tp->process.want_why);
    vstring_free(got_why);
    msg_capt_free(capture);
    if (nbdb_level >= NBDB_LEV_CODE_REINDEX) {
	allowed_prefix_free(parsed_allow_root_pfxs);
	allowed_prefix_free(parsed_allow_user_pfxs);
    }
    return (0);
}

 /*
  * The list of test cases. If you want to figure out what the tests do, the
  * data below shows their recipe.
  */
static const NBDB_PROCESS_TEST_CASE test_cases[] = {

    {.base = {.label = "normal_completion",
	      .action = test_nbdb_process},
	.mock_stat_source = {
	    .want_path = "/path/to/file",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_leg_idx = {
	    .want_path = "/path/to/file.db",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_parent = {
	    .want_path = "/path/to",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_slash_path = {
	    .want_path = "/path",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_slash = {
	    .want_path = "/",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_new_idx = {
	    .want_path = "/path/to/file.cdb",
	    .out_errno = ENOENT,
	},
	.mock_open = {
	    .want_path = "/path/to/file",
	    .want_uid = 0,
	    .want_gid = 0,
	    .out_errno = 0,
	    .out_data = "foo bar\nfoo :bar",
	},
	.mock_spawn = {
	    .want_args = {
		.argv = (char *[]) {DEF_COMMAND_DIR "/postmap", "cdb:/path/to/file", 0,},
		.uid = 0,
		.gid = 0,
		.export = (char *[]) {"TZ", "MAIL_CONFIG", "LANG", 0,},
		.time_limit = 100,
	    },
	    .out_status = 0,
	    .out_text = 0,
	},
	.params = {
	    .allow_root_pfxs = "/path/to",
	    .allow_user_pfxs = "/home/foo",
	    .migr_level = "enable-reindex",
	},
	.process = {
	    .in_new_type = "hash",
	    .in_source_path = "/path/to/file",
	    .want_status = NBDB_STAT_OK,
	    .want_why = 0,
	    .want_msg = "successfully executed",
	},
    },

    {.base = {.label = "respects_migr_level_disable",
	      .action = test_nbdb_process},
	.params = {
	    .migr_level = "disable",
	},
	.process = {
	    .want_status = NBDB_STAT_ERROR,
	    .want_why = "service is disabled",
	},
    },

    {.base = {.label = "propagates_nbdb_index_as_error",
	      .action = test_nbdb_process},
	.mock_stat_source = {
	    .want_path = "/path/to/file",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_leg_idx = {
	    .want_path = "/path/to/file.db",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_parent = {
	    .want_path = "/path/to",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_slash_path = {
	    .want_path = "/path",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_slash = {
	    .want_path = "/",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_new_idx = {
	    .want_path = "/path/to/file.cdb",
	    .out_errno = ENOENT,
	},
	.mock_open = {
	    .want_path = "/path/to/file",
	    .want_uid = 0,
	    .want_gid = 0,
	    .out_errno = 0,
	    .out_data = "foo bar\nfoo :bar",
	},
	.mock_spawn = {
	    .want_args = {
		.argv = (char *[]) {DEF_COMMAND_DIR "/postmap", "cdb:/path/to/file", 0,},
		.uid = 0,
		.gid = 0,
		.export = (char *[]) {"TZ", "MAIL_CONFIG", "LANG", 0,},
		.time_limit = 100,
	    },
	    .out_status = NBDB_STAT_ERROR,
	    .out_text = "sorry, I cannot do that",
	},
	.params = {
	    .allow_root_pfxs = "/path/to",
	    .allow_user_pfxs = "/home/foo",
	    .migr_level = "enable-reindex",
	},
	.process = {
	    .in_new_type = "hash",
	    .in_source_path = "/path/to/file",
	    .want_status = NBDB_STAT_ERROR,
	    .want_why = "cannot do that",
	},
    },

    {.base = {.label = "propagates_nbdb_safe_to_index_error",
	      .action = test_nbdb_process},
	.mock_stat_source = {
	    .want_path = "/path/to/file",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_leg_idx = {
	    .want_path = "/path/to/file.db",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_parent = {
	    .want_path = "/path/to",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IWGRP,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_slash_path = {
	    .want_path = "/path",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_slash = {
	    .want_path = "/",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_new_idx = {
	    .want_path = "/path/to/file.cdb",
	    .out_errno = ENOENT,
	},
	.mock_open = {
	    .want_path = "/path/to/file",
	    .want_uid = 0,
	    .want_gid = 0,
	    .out_errno = 0,
	    .out_data = "foo bar\nfoo :bar",
	},
	.params = {
	    .allow_root_pfxs = "/path/to",
	    .allow_user_pfxs = "/home/foo",
	    .migr_level = "enable-reindex",
	},
	.process = {
	    .in_new_type = "hash",
	    .in_source_path = "/path/to/file",
	    .want_status = NBDB_STAT_ERROR,
	    .want_why = "owned or writable by other user",
	},
    },

    {.base = {.label = "propagates_nbdb_sniffer_error",
	      .action = test_nbdb_process},
	.mock_stat_source = {
	    .want_path = "/path/to/file",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_leg_idx = {
	    .want_path = "/path/to/file.db",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_parent = {
	    .want_path = "/path/to",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_slash_path = {
	    .want_path = "/path",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_slash = {
	    .want_path = "/",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_new_idx = {
	    .want_path = "/path/to/file.cdb",
	    .out_errno = ENOENT,
	},
	.mock_open = {
	    .want_path = "/path/to/file",
	    .want_uid = 0,
	    .want_gid = 0,
	    .out_errno = EACCES,
	    .out_data = 0,
	},
	.params = {
	    .allow_root_pfxs = "/path/to",
	    .allow_user_pfxs = "/home/foo",
	    .migr_level = "enable-reindex",
	},
	.process = {
	    .in_new_type = "hash",
	    .in_source_path = "/path/to/file",
	    .want_status = NBDB_STAT_ERROR,
	    .want_why = "open lookup table source file /path/to/file",
	},
    },

    /*
     * Pathname prefix safety is enforced by nbdb_safe_to_index_as_xxx but it
     * is important enough to have its own end-to-end test.
     */
    {.base = {.label = "respects_allow_root_prefix",
	      .action = test_nbdb_process},
	.mock_stat_source = {
	    .want_path = "/path/to/file",
	    .out_errno = 0,
	    .out_st = {
		.st_mode = S_IRWXU,.st_uid = 1,.st_gid = 0,
	    },
	},
	.mock_stat_leg_idx = {
	    .want_path = "/path/to/file.db",
	    .out_errno = 0,
	    .out_st = {
		.st_mode = S_IRWXU,.st_uid = 1,.st_gid = 0,
	    },
	},
	.mock_stat_parent = {
	    .want_path = "/path/to",
	    .out_errno = 0,
	    .out_st = {
		.st_mode = S_IRWXU,.st_uid = 1,.st_gid = 0,
	    },
	},
	.mock_stat_slash_path = {
	    .want_path = "/path",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_slash = {
	    .want_path = "/",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_new_idx = {
	    .want_path = "/path/to/file.cdb",
	    .out_errno = ENOENT,
	},
	.mock_open = {
	    .want_path = "/path/to/file",
	    .want_uid = 1,
	    .want_gid = 0,
	    .out_errno = 0,
	    .out_data = "foo bar\nfoo :bar",
	},
	.params = {
	    .allow_root_pfxs = "/other/path",
	    .allow_user_pfxs = "/home/foo",
	    .migr_level = "enable-reindex",
	},
	.process = {
	    .in_new_type = "hash",
	    .in_source_path = "/path/to/file",
	    .want_status = NBDB_STAT_ERROR,
	    .want_why = "table /path/to/file has an unexpected pathname",
	},
    },

    {.base = {.label = "normal_completion_non_root_case",
	      .action = test_nbdb_process},
	.mock_stat_source = {
	    .want_path = "/path/to/file",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 1,.st_gid = 0,},
	},
	.mock_stat_leg_idx = {
	    .want_path = "/path/to/file.db",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 1,.st_gid = 0,},
	},
	.mock_stat_parent = {
	    .want_path = "/path/to",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 1,.st_gid = 0,},
	},
	.mock_stat_slash_path = {
	    .want_path = "/path",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_slash = {
	    .want_path = "/",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_new_idx = {
	    .want_path = "/path/to/file.cdb",
	    .out_errno = ENOENT,
	},
	.mock_open = {
	    .want_path = "/path/to/file",
	    .want_uid = 1,
	    .want_gid = 0,
	    .out_errno = 0,
	    .out_data = "foo bar\nfoo :bar",
	},
	.mock_spawn = {
	    .want_args = {
		.argv = (char *[]) {DEF_COMMAND_DIR "/postmap", "cdb:/path/to/file", 0,},
		.uid = 1,
		.gid = 0,
		.export = (char *[]) {"TZ", "MAIL_CONFIG", "LANG", 0,},
		.time_limit = 100,
	    },
	    .out_status = 0,
	    .out_text = 0,
	},
	.params = {
	    .allow_root_pfxs = "/somewhere",
	    .allow_user_pfxs = "/path/to",
	    .migr_level = "enable-reindex",
	},
	.process = {
	    .in_new_type = "hash",
	    .in_source_path = "/path/to/file",
	    .want_status = NBDB_STAT_OK,
	    .want_why = 0,
	    .want_msg = "successfully executed",
	},
    },

    {.base = {.label = "respects_allow_user_prefix",
	      .action = test_nbdb_process},
	.mock_stat_source = {
	    .want_path = "/path/to/file",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 1,.st_gid = 0,},
	},
	.mock_stat_leg_idx = {
	    .want_path = "/path/to/file.db",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 1,.st_gid = 0,},
	},
	.mock_stat_parent = {
	    .want_path = "/path/to",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 1,.st_gid = 0,},
	},
	.mock_stat_slash_path = {
	    .want_path = "/path",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_slash = {
	    .want_path = "/",
	    .out_errno = 0,
	    .out_st = {.st_mode = S_IRWXU,.st_uid = 0,.st_gid = 0,},
	},
	.mock_stat_new_idx = {
	    .want_path = "/path/to/file.cdb",
	    .out_errno = ENOENT,
	},
	.mock_open = {
	    .want_path = "/path/to/file",
	    .want_uid = 1,
	    .want_gid = 0,
	    .out_errno = 0,
	    .out_data = "foo bar\nfoo :bar",
	},
	.params = {
	    .allow_root_pfxs = "/somewhere",
	    .allow_user_pfxs = "/other/path",
	    .migr_level = "enable-reindex",
	},
	.process = {
	    .in_new_type = "hash",
	    .in_source_path = "/path/to/file",
	    .want_status = NBDB_STAT_ERROR,
	    .want_why = "unexpected pathname",
	},
    },

    {0},
};

PTEST_MAIN(test_cases);
