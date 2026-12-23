/* SPDX-License-Identifier: MIT */
/*
 * test.h - a deliberately tiny unit-test harness.
 *
 * A suite is a NULL-terminated array of struct test_case.  Every test is a
 * void function; a failed ASSERT_* records the failure and returns from the
 * test at once, so later assertions never run on bad state.
 */
#ifndef WORKLOG_TEST_H
#define WORKLOG_TEST_H

#include <string.h>

struct test_case {
	const char *name;
	void (*fn)(void);
};

/** Record a failure of the running test (use via the ASSERT_* macros). */
void test_fail(const char *file, int line, const char *fmt, ...);

/** Run every case of a suite; returns the number of failed cases. */
int test_run_suite(const char *name, const struct test_case *cases);

/** Number of failures recorded so far by the running test. */
int test_failures(void);

#define ASSERT_TRUE(cond)                                                      \
	do {                                                                   \
		if (!(cond)) {                                                 \
			test_fail(__FILE__, __LINE__, "not true: %s", #cond);  \
			return;                                                \
		}                                                              \
	} while (0)

#define ASSERT_EQ(a, b)                                                        \
	do {                                                                   \
		long long a_ = (long long)(a);                                 \
		long long b_ = (long long)(b);                                 \
		if (a_ != b_) {                                                \
			test_fail(__FILE__, __LINE__,                          \
				  "%s == %s: got %lld, want %lld", #a, #b, a_, \
				  b_);                                         \
			return;                                                \
		}                                                              \
	} while (0)

#define ASSERT_STR_EQ(a, b)                                                    \
	do {                                                                   \
		const char *a_ = (a);                                          \
		const char *b_ = (b);                                          \
		if (!a_ || !b_ || strcmp(a_, b_) != 0) {                       \
			test_fail(__FILE__, __LINE__,                          \
				  "%s == %s: got \"%s\", want \"%s\"", #a, #b, \
				  a_ ? a_ : "(null)", b_ ? b_ : "(null)");     \
			return;                                                \
		}                                                              \
	} while (0)

#define ASSERT_NULL(p)	   ASSERT_TRUE((p) == NULL)
#define ASSERT_NOT_NULL(p) ASSERT_TRUE((p) != NULL)

#endif /* WORKLOG_TEST_H */
