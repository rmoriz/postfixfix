/*++
/* NAME
/*	ptest 3
/* SUMMARY
/*	minimal TAP test driver for Postfix unit tests
/* SYNOPSIS
/*	#include <ptest.h>
/* DESCRIPTION
/*	See ptest.h.  This module implements the driver and the assertions.
/*
/*	Each case runs in a forked child.  The parent collects the child's
/*	diagnostics through a pipe, so a case that crashes is reported as a
/*	crash against that case instead of ending the run, and mock state that
/*	a case installs cannot leak into the next case.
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
#include <sys/wait.h>
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <regex.h>

 /*
  * Utility library.
  */
#include <msg.h>
#include <msg_vstream.h>
#include <stringops.h>
#include <vstring.h>

 /*
  * Test library.
  */
#include <ptest.h>

#define PTEST_EXIT_FAIL		1
#define PTEST_EXIT_SKIP		77
#define PTEST_DIAG_SIZE		4096

static int ptest_diag_fd = STDERR_FILENO;
static int ptest_failures;
static int ptest_skipped;
static int ptest_last_fatal = -1;

/* ptest_emit - write one diagnostic line */

static void ptest_emit(const char *file, int line, const char *fmt,...)
{
    char    buf[PTEST_DIAG_SIZE];
    va_list ap;
    int     n;

    va_start(ap, fmt);
    if (file != 0)
	n = snprintf(buf, sizeof(buf), "%s:%d: ", file, line);
    else
	n = 0;
    if (n < 0)
	n = 0;
    vsnprintf(buf + n, sizeof(buf) - n, fmt, ap);
    va_end(ap);
    (void) write(ptest_diag_fd, buf, strlen(buf));
    (void) write(ptest_diag_fd, "\n", 1);
}

/* ptest_assert_int - compare integers */

void    ptest_assert_int(const char *file, int line, const char *expr,
			         long want, long got)
{
    if (want != got) {
	ptest_failures++;
	ptest_emit(file, line, "%s: got %ld, want %ld", expr, got, want);
    }
}

void    ptest_assert_uint(const char *file, int line, const char *expr,
			          unsigned long want, unsigned long got)
{
    if (want != got) {
	ptest_failures++;
	ptest_emit(file, line, "%s: got %lu, want %lu", expr, got, want);
    }
}

/* ptest_assert_bool - compare booleans */

void    ptest_assert_bool(const char *file, int line, const char *expr,
			          int want, int got)
{
    if (want != got) {
	ptest_failures++;
	ptest_emit(file, line, "%s: got %s, want %s", expr,
		   got ? "true" : "false", want ? "true" : "false");
    }
}

/* ptest_assert_ptr - compare pointers */

void    ptest_assert_ptr(const char *file, int line, const char *expr,
			         const void *want, const void *got)
{
    if (want != got) {
	ptest_failures++;
	ptest_emit(file, line, "%s: got %p, want %p", expr, got, want);
    }
}

/* ptest_assert_str - compare strings; NULL and "" are different */

void    ptest_assert_str(const char *file, int line, const char *expr,
			         const char *want, const char *got)
{
    if (want == 0 || got == 0) {
	if (want != got) {
	    ptest_failures++;
	    ptest_emit(file, line, "%s: got '%s', want '%s'", expr,
		       got ? got : "NULL", want ? want : "NULL");
	}
	return;
    }
    if (strcmp(want, got) != 0) {
	ptest_failures++;
	ptest_emit(file, line, "%s: got '%s', want '%s'", expr, got, want);
    }
}

/* ptest_assert_str_substr - substring comparison */

void    ptest_assert_str_substr(const char *file, int line, const char *expr,
			                const char *haystack,
				        const char *needle)
{
    if (haystack == 0 || needle == 0 || strstr(haystack, needle) == 0) {
	ptest_failures++;
	ptest_emit(file, line, "%s: '%s' does not contain '%s'", expr,
		   haystack ? haystack : "NULL", needle ? needle : "NULL");
    }
}

/* ptest_assert_mem - compare memory areas */

void    ptest_assert_mem(const char *file, int line, const char *expr,
			         const void *want, const void *got, size_t len)
{
    if (want == 0 || got == 0 || memcmp(want, got, len) != 0) {
	ptest_failures++;
	ptest_emit(file, line, "%s: %lu bytes differ", expr,
		   (unsigned long) len);
    }
}

/* ptest_assert_argv - compare an ARGV against a want list */

void    ptest_assert_argv(const char *file, int line, const char *expr,
			          const PTEST_WANT_ARGV *want, const ARGV *got)
{
    ssize_t i;

    if (want->argc != (got ? got->argc : -1)) {
	ptest_failures++;
	ptest_emit(file, line, "%s: got argc %ld, want %ld", expr,
		   got ? (long) got->argc : -1L, (long) want->argc);
	return;
    }
    for (i = 0; i < want->argc; i++) {
	if (want->argv[i] == 0 || got->argv[i] == 0) {
	    if (want->argv[i] != got->argv[i]) {
		ptest_failures++;
		ptest_emit(file, line, "%s: [%ld] got '%s', want '%s'", expr,
			   (long) i, got->argv[i] ? got->argv[i] : "NULL",
			   want->argv[i] ? want->argv[i] : "NULL");
	    }
	    continue;
	}
	if (strcmp(want->argv[i], got->argv[i]) != 0) {
	    ptest_failures++;
	    ptest_emit(file, line, "%s: [%ld] got '%s', want '%s'", expr,
		       (long) i, got->argv[i], want->argv[i]);
	}
    }
}

/* ptest_assert_msg - compare captured log output */

void    ptest_assert_msg(const char *file, int line, const char *expr,
			         int mode, MSG_CAPTURE *cap, const char *want)
{
    const char *got = (cap != 0) ? msg_capt_expose(cap) : 0;

    if (got == 0)
	got = "";
    switch (mode) {
    case PTEST_MSG_MODE_NONE:
	if (*got != 0) {
	    ptest_failures++;
	    ptest_emit(file, line, "%s: got '%s', want no output", expr, got);
	}
	break;
    case PTEST_MSG_MODE_EXACT:
	if (want == 0 || strcmp(got, want) != 0) {
	    ptest_failures++;
	    ptest_emit(file, line, "%s: got '%s', want '%s'", expr, got,
		       want ? want : "NULL");
	}
	break;
    case PTEST_MSG_MODE_SUBSTR:
	if (want == 0 || strstr(got, want) == 0) {
	    ptest_failures++;
	    ptest_emit(file, line, "%s: '%s' does not contain '%s'", expr, got,
		       want ? want : "NULL");
	}
	break;
    default:
	ptest_failures++;
	ptest_emit(file, line, "%s: bad message match mode %d", expr, mode);
    }
}

/* ptest_expect_fatal - check that fn() dies the way Postfix dies */

void    ptest_expect_fatal(const char *file, int line, const char *expr,
			           void (*fn) (void), const char *want_msg)
{
    int     fds[2];
    pid_t   pid;
    char    buf[PTEST_DIAG_SIZE];
    ssize_t n, total;
    int     status;

    ptest_last_fatal = -1;
    if (pipe(fds) < 0) {
	ptest_failures++;
	ptest_emit(file, line, "%s: pipe: %m", expr);
	return;
    }
    if ((pid = fork()) < 0) {
	ptest_failures++;
	ptest_emit(file, line, "%s: fork: %m", expr);
	(void) close(fds[0]);
	(void) close(fds[1]);
	return;
    }
    if (pid == 0) {
	(void) close(fds[0]);
	(void) dup2(fds[1], STDOUT_FILENO);
	(void) dup2(fds[1], STDERR_FILENO);
	(void) close(fds[1]);
	fn();
	_exit(0);
    }
    (void) close(fds[1]);
    total = 0;
    while ((n = read(fds[0], buf + total, sizeof(buf) - 1 - total)) > 0)
	if ((total += n) >= (ssize_t) (sizeof(buf) - 1))
	    break;
    buf[total] = 0;
    (void) close(fds[0]);
    (void) waitpid(pid, &status, 0);

    if (WIFEXITED(status) && WEXITSTATUS(status) == 1)
	ptest_last_fatal = 0;
    else if (WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT)
	ptest_last_fatal = 1;
    else
	ptest_last_fatal = -1;

    if (ptest_last_fatal < 0) {
	ptest_failures++;
	ptest_emit(file, line,
		   "%s: got %s, want exit 1 (msg_fatal) or SIGABRT (msg_panic)",
		   expr,
		   WIFSIGNALED(status) ? "a signal other than SIGABRT"
		   : "an exit status other than 1");
	return;
    }
    if (want_msg != 0 && strstr(buf, want_msg) == 0) {
	ptest_failures++;
	ptest_emit(file, line, "%s: output '%s' does not contain '%s'",
		   expr, buf, want_msg);
    }
}

/* ptest_expect_fatal_status - observed disposition of the last such check */

int     ptest_expect_fatal_status(void)
{
    return (ptest_last_fatal);
}

/* ptest_skip - mark the current case as skipped */

void    ptest_skip(const char *file, int line, const char *fmt,...)
{
    char    buf[PTEST_DIAG_SIZE];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    ptest_skipped = 1;
    ptest_emit(0, 0, "SKIP %s", buf);
}

/* ptest_fail - record an unconditional failure */

void    ptest_fail(const char *file, int line, const char *fmt,...)
{
    char    buf[PTEST_DIAG_SIZE];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    ptest_failures++;
    ptest_emit(file, line, "%s", buf);
}

/* ptest_compile_filter - compile the --filter expression */

static int ptest_compile_filter(const char *pattern, regex_t * re)
{
    return (regcomp(re, pattern, REG_EXTENDED | REG_NOSUB));
}

/* ptest_run_one - run one case in a child and report it */

static int ptest_run_one(const PTEST_CASE *tp, const char *label, int n)
{
    int     fds[2];
    pid_t   pid;
    char    buf[PTEST_DIAG_SIZE];
    ssize_t nr, total;
    int     status;
    const char *skip_reason;

    ptest_failures = 0;
    ptest_skipped = 0;

    if (pipe(fds) < 0) {
	printf("not ok %d - %s\n# pipe: %m\n", n, label);
	return (1);
    }
    if ((pid = fork()) < 0) {
	(void) close(fds[0]);
	(void) close(fds[1]);
	printf("not ok %d - %s\n# fork: %m\n", n, label);
	return (1);
    }
    if (pid == 0) {
	(void) close(fds[0]);
	ptest_diag_fd = fds[1];
	if (tp->setup != 0)
	    tp->setup();
	(void) tp->action(tp);
	if (tp->teardown != 0)
	    tp->teardown();
	(void) close(fds[1]);
	_exit(ptest_skipped ? PTEST_EXIT_SKIP
	      : ptest_failures ? PTEST_EXIT_FAIL : 0);
    }
    (void) close(fds[1]);
    total = 0;
    while ((nr = read(fds[0], buf + total, sizeof(buf) - 1 - total)) > 0)
	if ((total += nr) >= (ssize_t) (sizeof(buf) - 1))
	    break;
    buf[total] = 0;
    (void) close(fds[0]);
    (void) waitpid(pid, &status, 0);

    skip_reason = 0;
    if (WIFEXITED(status) && WEXITSTATUS(status) == PTEST_EXIT_SKIP) {
	char   *p = strstr(buf, "SKIP ");
	skip_reason = p ? p + 5 : "skipped";
	if ((p = strchr((char *) skip_reason, '\n')) != 0)
	    *p = 0;
	printf("ok %d - %s # SKIP %s\n", n, label, skip_reason);
	return (0);
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
	printf("ok %d - %s\n", n, label);
	return (0);
    }
    if (WIFSIGNALED(status)) {
	printf("not ok %d - %s\n# crash: signal %d\n", n, label,
	       WTERMSIG(status));
	return (1);
    }
    printf("not ok %d - %s\n", n, label);
    if (buf[0] != 0) {
	char   *line, *save;
	for (line = strtok_r(buf, "\n", &save); line != 0;
	     line = strtok_r((char *) 0, "\n", &save))
	    printf("#   %s\n", line);
    }
    return (1);
}

/* ptest_run - run a NULL-terminated case table */

int     ptest_run(int argc, char **argv, const PTEST_CASE *base,
		          size_t stride, size_t count)
{
    const PTEST_CASE *tp;
    const char *filter = 0;
    int     list_only = 0;
    int     i, n, pass = 0, fail = 0, skip = 0;
    int     selected = 0;
    regex_t re;
    int     have_re = 0;

    msg_vstream_init("ptest", VSTREAM_ERR);

    for (i = 1; i < argc; i++) {
	if (strcmp(argv[i], "--list") == 0)
	    list_only = 1;
	else if (strcmp(argv[i], "--filter") == 0 && i + 1 < argc)
	    filter = argv[++i];
	else if (strncmp(argv[i], "--filter=", 9) == 0)
	    filter = argv[i] + 9;
	else {
	    msg_warn("usage: %s [--list] [--filter REGEX]", argv[0]);
	    return (2);
	}
    }
    if (filter != 0) {
	if (ptest_compile_filter(filter, &re) != 0) {
	    msg_warn("bad --filter regular expression: %s", filter);
	    return (2);
	}
	have_re = 1;
    }
    /*
     * Validate the table and count the cases.
     */
    for (n = 0; n < (int) count; n++) {
	tp = (const PTEST_CASE *) ((const char *) base + n * stride);
	if (tp->label == 0) {
	    count = n;
	    break;
	}
    }
    if (count == 0) {
	msg_warn("empty test case table");
	return (2);
    }
    if (list_only) {
	for (n = 0; n < (int) count; n++) {
	    tp = (const PTEST_CASE *) ((const char *) base + n * stride);
	    if (have_re && regexec(&re, tp->label, 0, (regmatch_t *) 0, 0))
		continue;
	    printf("%s\n", tp->label);
	}
	if (have_re)
	    regfree(&re);
	return (0);
    }
    /*
     * The plan must count the cases that will actually run.
     */
    for (n = 0; n < (int) count; n++) {
	tp = (const PTEST_CASE *) ((const char *) base + n * stride);
	if (tp->label == 0)
	    break;
	if (have_re && regexec(&re, tp->label, 0, (regmatch_t *) 0, 0))
	    continue;
	selected++;
    }
    printf("TAP version 13\n1..%d\n", selected);
    selected = 0;
    for (n = 0; n < (int) count; n++) {
	tp = (const PTEST_CASE *) ((const char *) base + n * stride);
	if (tp->label == 0)
	    break;
	if (have_re && regexec(&re, tp->label, 0, (regmatch_t *) 0, 0))
	    continue;
	selected++;
	switch (ptest_run_one(tp, tp->label, selected)) {
	case 0:
	    /*
	     * ok or skip; distinguish from the child's exit status inside.
	     */
	    if (ptest_skipped)
		skip++;
	    else
		pass++;
	    break;
	default:
	    fail++;
	    break;
	}
    }
    if (have_re)
	regfree(&re);
    msg_info("PASS=%d FAIL=%d SKIP=%d", pass, fail, skip);
    return (fail != 0);
}
