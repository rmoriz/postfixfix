#ifndef _PTEST_H_INCLUDED_
#define _PTEST_H_INCLUDED_

/*++
/* NAME
/*	ptest 3h
/* SUMMARY
/*	minimal TAP test driver for Postfix unit tests
/* SYNOPSIS
/*	#include <ptest.h>
/*
/*	struct PTEST_CASE {
/*	const char *label;
/*	int	(*action)(const struct PTEST_CASE *);
/*	void	(*setup)(void);
/*	void	(*teardown)(void);
/*	};
/*
/*	PTEST_MAIN(cases)
/* DESCRIPTION
/*	ptest_run() runs NULL-terminated case tables and writes TAP to the
/*	standard output. Each case runs in a forked child, so a crashing case
/*	is reported as a crash instead of ending the run, and mock state armed
/*	in one case cannot leak into the next.
/*
/*	Case tables may embed extra per-case data after the common prefix:
/* .nf
/*	typedef struct {
/*	    PTEST_CASE base;
/*	    const char *in_hostaddr;
/*	    int want_return;
/*	} MY_CASE;
/* .fi
/*	PTEST_MAIN() passes the element stride, so the driver walks such a
/*	table correctly and calls the action with a pointer to the common
/*	prefix. Tables must end with a zero-filled element.
/*
/*	Command line:
/* .IP --list
/*	Print one case label per line and exit.
/* .IP --filter REGEX
/*	Run only the cases whose label matches REGEX (POSIX extended).
/* LICENSE
/* .ad
/* .fi
/*	The Secure Mailer license must be distributed with this software.
/* AUTHOR(S)
/*	Postfix test harness
/*--*/

#include <sys_defs.h>
#include <stddef.h>

 /*
  * Utility library.
  */
#include <argv.h>
#include <msg_capture.h>

typedef struct PTEST_CASE {
    const char *label;			/* test name */
    int     (*action) (const struct PTEST_CASE *);	/* returning 0 = success */
    void    (*setup) (void);		/* optional; runs in the child */
    void    (*teardown) (void);		/* optional; runs in the child */
} PTEST_CASE;

extern int ptest_run(int, char **, const PTEST_CASE *, size_t, size_t);

 /*
  * Instantiates main() in the test's own translation unit. A shared main()
  * cannot work: tests have different global symbols, and some have alternate
  * mains selected at compile time.
  */
#define PTEST_MAIN(cases) \
    int main(int argc, char **argv) { \
	return (ptest_run(argc, argv, (const PTEST_CASE *) (cases), \
			  sizeof((cases)[0]), \
			  sizeof(cases) / sizeof((cases)[0]) - 1)); \
    }

 /*
  * Expected argv, for PTEST_ARGV().  NULL and "" are different elements.
  */
#define PTEST_ARGV_MAX	16
typedef struct {
    ssize_t argc;
    const char *argv[PTEST_ARGV_MAX];
} PTEST_WANT_ARGV;

 /*
  * Assertions. Each records file:line, the expression, and what was expected
  * versus what was seen.
  */
extern void ptest_assert_int(const char *, int, const char *, long, long);
extern void ptest_assert_uint(const char *, int, const char *, unsigned long,
	                              unsigned long);
extern void ptest_assert_bool(const char *, int, const char *, int, int);
extern void ptest_assert_ptr(const char *, int, const char *, const void *,
	                             const void *);
extern void ptest_assert_str(const char *, int, const char *, const char *,
	                             const char *);
extern void ptest_assert_str_substr(const char *, int, const char *,
	                                    const char *, const char *);
extern void ptest_assert_mem(const char *, int, const char *, const void *,
	                             const void *, size_t);
extern void ptest_assert_argv(const char *, int, const char *,
	                              const PTEST_WANT_ARGV *, const ARGV *);

 /*
  * Message capture assertions. PTEST_MSG_MODE_NONE requires that nothing was
  * logged; the other modes compare the captured text exactly or as a
  * substring.
  */
#define PTEST_MSG_MODE_NONE	0
#define PTEST_MSG_MODE_EXACT	1
#define PTEST_MSG_MODE_SUBSTR	2

extern void ptest_assert_msg(const char *, int, const char *, int,
	                             MSG_CAPTURE *, const char *);

 /*
  * Expected fatal. Runs fn() in a child and accepts the two dispositions
  * Postfix uses: exit status 1 (msg_fatal) or SIGABRT (msg_panic). The
  * captured message must contain want_msg when it is not null.
  */
extern void ptest_expect_fatal(const char *, int, const char *, void (*) (void),
	                               const char *);
extern int ptest_expect_fatal_status(void);

extern void ptest_skip(const char *, int, const char *, ...);
extern void ptest_fail(const char *, int, const char *, ...);

#define PTEST_INT(want, got) \
    ptest_assert_int(__FILE__, __LINE__, #got, (long) (want), (long) (got))
#define PTEST_UINT(want, got) \
    ptest_assert_uint(__FILE__, __LINE__, #got, \
		      (unsigned long) (want), (unsigned long) (got))
#define PTEST_BOOL(want, got) \
    ptest_assert_bool(__FILE__, __LINE__, #got, (want) != 0, (got) != 0)
#define PTEST_PTR(want, got) \
    ptest_assert_ptr(__FILE__, __LINE__, #got, (const void *) (want), \
		     (const void *) (got))
#define PTEST_STR(want, got) \
    ptest_assert_str(__FILE__, __LINE__, #got, (want), (got))
#define PTEST_STR_SUBSTR(haystack, needle) \
    ptest_assert_str_substr(__FILE__, __LINE__, #haystack, (haystack), (needle))
#define PTEST_MEM(want, got, len) \
    ptest_assert_mem(__FILE__, __LINE__, #got, (want), (got), (len))
#define PTEST_ARGV(want, got) \
    ptest_assert_argv(__FILE__, __LINE__, #got, (want), (got))
#define PTEST_MSG_EXACT(cap, want) \
    ptest_assert_msg(__FILE__, __LINE__, #cap, PTEST_MSG_MODE_EXACT, \
		     (cap), (want))
#define PTEST_MSG_SUBSTR(cap, want) \
    ptest_assert_msg(__FILE__, __LINE__, #cap, PTEST_MSG_MODE_SUBSTR, \
		     (cap), (want))
#define PTEST_MSG_NONE(cap) \
    ptest_assert_msg(__FILE__, __LINE__, #cap, PTEST_MSG_MODE_NONE, \
		     (cap), (char *) 0)
#define PTEST_EXPECT_FATAL(fn, want_msg) \
    ptest_expect_fatal(__FILE__, __LINE__, #fn, (fn), (want_msg))
#define PTEST_SKIP(...) \
    ptest_skip(__FILE__, __LINE__, __VA_ARGS__)
#define PTEST_FAIL(...) \
    ptest_fail(__FILE__, __LINE__, __VA_ARGS__)

/* LICENSE
/* .ad
/* .fi
/*	The Secure Mailer license must be distributed with this software.
/*--*/

#endif
