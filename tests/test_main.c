/* SPDX-License-Identifier: MIT */
/*
 * test_main.c - runs every suite and prints a pass/fail summary.
 *
 * Suites are listed by hand: self-registration needs compiler extensions
 * and one explicit list is easier to read.
 */
#include <stdarg.h>
#include <stdio.h>

#include "test.h"
#include "util.h"

static long alloc_countdown;

static bool alloc_hook(size_t size)
{
	(void)size;
	return alloc_countdown > 0 && --alloc_countdown == 0;
}

void test_alloc_fail_nth(long n)
{
	alloc_countdown = n;
	util_set_alloc_hook(alloc_hook);
}

void test_alloc_reset(void)
{
	util_set_alloc_hook(NULL);
	alloc_countdown = 0;
}

static int failures_in_test;

void test_fail(const char *file, int line, const char *fmt, ...)
{
	va_list ap;

	failures_in_test++;
	fprintf(stderr, "    %s:%d: ", file, line);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}

int test_failures(void)
{
	return failures_in_test;
}

int test_run_suite(const char *name, const struct test_case *cases)
{
	int failed = 0;
	int total = 0;

	for (; cases->name; cases++) {
		failures_in_test = 0;
		cases->fn();
		total++;
		if (failures_in_test) {
			fprintf(stderr, "  FAIL %s.%s\n", name, cases->name);
			failed++;
		}
	}
	printf("%-10s %3d tests, %d failed\n", name, total, failed);
	return failed;
}

/* clang-format off */
extern const struct test_case harness_tests[];
extern const struct test_case util_tests[];
extern const struct test_case date_tests[];
extern const struct test_case ticket_tests[];
extern const struct test_case entry_tests[];
extern const struct test_case todo_tests[];

static const struct {
	const char *name;
	const struct test_case *cases;
} suites[] = {
	{ "harness", harness_tests },
	{ "util", util_tests },
	{ "date", date_tests },
	{ "ticket", ticket_tests },
	{ "entry", entry_tests },
	{ "todo", todo_tests },
};
/* clang-format on */

int main(void)
{
	int failed = 0;
	size_t i;

	for (i = 0; i < sizeof(suites) / sizeof(suites[0]); i++)
		failed += test_run_suite(suites[i].name, suites[i].cases);

	printf("%s: %d failed case(s)\n", failed ? "FAILED" : "PASSED", failed);
	return failed ? 1 : 0;
}
