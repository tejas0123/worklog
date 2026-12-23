/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "cli.h"
#include "test.h"

#define DATA "tests_tmp_cli.dat"
#define OUT  "tests_tmp_cli.out"
#define ERR  "tests_tmp_cli.err"
#define HELP "tests_tmp_cli.help"

static const struct cmd demo = {
	"demo", "demo [options] A [B]", "A demo.", NULL, NULL, NULL, 0
};

static const struct optspec demo_spec[] = {
	{ "name", true, false },
	{ "flag", false, false },
	{ "tag", true, true },
};

static FILE *help_fp;
static FILE *err_fp;

/* Send help and error text to files so the test log stays readable. */
static void quiet(void)
{
	help_fp = fopen(HELP, "wb");
	err_fp = fopen(ERR, "wb");
	cli_set_streams(help_fp, err_fp);
}

static void unquiet(void)
{
	cli_set_streams(NULL, NULL);
	if (help_fp)
		fclose(help_fp);
	if (err_fp)
		fclose(err_fp);
	help_fp = err_fp = NULL;
}

static void test_args_values_flags_and_positionals(void)
{
	char *argv[] = { "--name", "x", "one", "--flag", "--tag=a",
			 "--tag",  "b", "-",   "--",	 "--two" };
	struct args a;

	quiet();
	ASSERT_EQ(args_parse(&demo, 10, argv, demo_spec, 3, 1, 4, &a), 0);
	ASSERT_STR_EQ(a.opt[0], "x");
	ASSERT_STR_EQ(a.opt[1], "");
	ASSERT_EQ(a.npos, 3);
	ASSERT_STR_EQ(a.pos[0], "one");
	ASSERT_STR_EQ(a.pos[1], "-");	  /* a lone dash is an argument */
	ASSERT_STR_EQ(a.pos[2], "--two"); /* after "--" nothing is an option */
	ASSERT_EQ(a.rep.len, 2);
	ASSERT_STR_EQ(*(char **)vec_at(&a.rep, 1), "b");
	args_free(&a);
	unquiet();
}

static void expect_usage_error(int argc, char **argv, size_t minp, size_t maxp)
{
	struct args a;
	int rc;

	quiet();
	rc = args_parse(&demo, argc, argv, demo_spec, 3, minp, maxp, &a);
	args_free(&a);
	unquiet();
	ASSERT_EQ(rc, -EINVAL);
}

static void test_args_errors(void)
{
	char *unknown[] = { "--nope" };
	char *shortopt[] = { "-x" };
	char *noval[] = { "--name" };
	char *flagval[] = { "--flag=1" };
	char *toomany[] = { "a", "b", "c" };
	char *none[] = { "--flag" };

	expect_usage_error(1, unknown, 0, 1);
	expect_usage_error(1, shortopt, 0, 1);
	expect_usage_error(1, noval, 0, 1);
	expect_usage_error(1, flagval, 0, 1);
	expect_usage_error(3, toomany, 0, 2);
	expect_usage_error(1, none, 1, 2); /* missing positional */
}

static void test_args_help_is_printed_not_an_error(void)
{
	char *argv[] = { "--flag", "--help" };
	struct args a;
	char *txt;

	quiet();
	ASSERT_EQ(args_parse(&demo, 2, argv, demo_spec, 3, 1, 1, &a), 0);
	ASSERT_TRUE(a.help);
	args_free(&a);
	unquiet();
	txt = test_read_file(HELP);
	ASSERT_TRUE(strstr(txt, "Usage: worklog demo [options] A [B]") != NULL);
	free(txt);
	remove(OUT);
	remove(ERR);
	remove(HELP);
}

static void test_exit_codes(void)
{
	ASSERT_EQ(cli_exit_code(0), EXIT_OK);
	ASSERT_EQ(cli_exit_code(-EINVAL), EXIT_USAGE);
	ASSERT_EQ(cli_exit_code(-ERANGE), EXIT_USAGE);
	ASSERT_EQ(cli_exit_code(-ENOENT), EXIT_NOTFOUND);
	ASSERT_EQ(cli_exit_code(-EBADMSG), EXIT_CORRUPT);
	ASSERT_EQ(cli_exit_code(-ENOMEM), EXIT_NOMEM);
	ASSERT_EQ(cli_exit_code(-EEXIST), EXIT_EXISTS);
	ASSERT_EQ(cli_exit_code(-EIO), EXIT_FAIL);
}

/* ---- whole commands, in process ------------------------------------------------ */

static void cli_setup(struct cli *c)
{
	memset(c, 0, sizeof(*c));
	store_init(&c->st);
	c->out.fp = fopen(OUT, "wb");
	c->path = DATA;
	c->today.y = 2026;
	c->today.m = 12;
	c->today.d = 23;
}

static void cli_teardown(struct cli *c)
{
	if (c->out.fp)
		fclose(c->out.fp);
	store_free(&c->st);
	unquiet();
}

static void cleanup(void)
{
	remove(DATA);
	remove(DATA ".bak");
	remove(DATA ".tmp");
	remove(OUT);
	remove(ERR);
}

/* Run a command line given as one string of space separated words. */
static int run(struct cli *c, const char *cmdline)
{
	char *copy = str_dup(cmdline), *argv[24], *p;
	int argc = 0, rc;

	if (!copy)
		return -ENOMEM;
	for (p = strtok(copy, " "); p && argc < 24; p = strtok(NULL, " "))
		argv[argc++] = p;
	rc = cli_run(c, argc, argv);
	free(copy);
	return rc;
}

static void test_run_ticket_lifecycle_persists_to_file(void)
{
	struct cli c;
	struct store check;

	cleanup();
	cli_setup(&c);
	quiet();
	ASSERT_EQ(run(&c, "ticket add isw-1 Fix login --epic Auth"), 0);
	ASSERT_EQ(run(&c, "ticket add ISW-2 Other --status done"), 0);
	ASSERT_EQ(run(&c, "ticket edit ISW-1 --assignee carol"), 0);
	ASSERT_EQ(run(&c, "ticket rm ISW-2"), 0);
	ASSERT_EQ(run(&c, "log add --mood 5 --ticket isw-1 Did a thing"), 0);
	ASSERT_EQ(run(&c, "todo add Call Bob --due 2026-12-30"), 0);
	ASSERT_EQ(run(&c, "todo done 1"), 0);
	cli_teardown(&c);

	store_init(&check);
	ASSERT_EQ(store_load(&check, DATA), 0);
	ASSERT_EQ(check.tickets.len, 1);
	ASSERT_STR_EQ(ticket_find(&check, "ISW-1")->assignee, "carol");
	ASSERT_STR_EQ(ticket_find(&check, "ISW-1")->summary, "Fix login");
	ASSERT_EQ(check.entries.len, 1);
	ASSERT_TRUE(todo_find(&check, 1)->done);
	store_free(&check);
	cleanup();
}

static void test_run_reports_errors_with_right_codes(void)
{
	struct cli c;

	cleanup();
	cli_setup(&c);
	quiet();
	ASSERT_EQ(run(&c, "ticket add ISW-1 x"), 0);
	ASSERT_EQ(cli_exit_code(run(&c, "ticket add ISW-1 y")), EXIT_EXISTS);
	ASSERT_EQ(cli_exit_code(run(&c, "ticket show ISW-9")), EXIT_NOTFOUND);
	ASSERT_EQ(cli_exit_code(run(&c, "ticket add bad x")), EXIT_USAGE);
	ASSERT_EQ(cli_exit_code(run(&c, "view 2026-02-30")), EXIT_USAGE);
	ASSERT_EQ(cli_exit_code(run(&c, "nonsense")), EXIT_USAGE);
	ASSERT_EQ(cli_exit_code(run(&c, "todo rm 42")), EXIT_NOTFOUND);
	cli_teardown(&c);
	cleanup();
}

static void test_run_corrupt_file_is_reported_not_overwritten(void)
{
	struct cli c;
	char *before, *after;

	cleanup();
	ASSERT_EQ(test_write_file(DATA, "#worklog v1\nbogus\n"), 0);
	before = test_read_file(DATA);
	cli_setup(&c);
	quiet();
	ASSERT_EQ(cli_exit_code(run(&c, "ticket add ISW-1 x")), EXIT_CORRUPT);
	cli_teardown(&c);
	after = test_read_file(DATA);
	ASSERT_STR_EQ(after, before); /* user data is never clobbered */
	free(before);
	free(after);
	cleanup();
}

static void test_run_view_week_and_month(void)
{
	struct cli c;
	char *txt;

	cleanup();
	cli_setup(&c);
	quiet();
	ASSERT_EQ(run(&c, "log add --date 2026-12-21 monday"), 0);
	ASSERT_EQ(run(&c, "log add --date 2026-11-30 november"), 0);
	fclose(c.out.fp);
	c.out.fp = fopen(OUT, "wb");
	ASSERT_EQ(run(&c, "view --week"), 0);
	fclose(c.out.fp);
	c.out.fp = NULL;
	txt = test_read_file(OUT);
	ASSERT_TRUE(strstr(txt, "monday") != NULL);
	ASSERT_TRUE(strstr(txt, "november") == NULL);
	free(txt);
	cli_teardown(&c);
	cleanup();
}

static int log_once(void)
{
	struct cli c;
	int rc;

	cleanup();
	cli_setup(&c);
	quiet();
	rc = run(&c, "log add --ticket ISW-1 --achievement big win text here");
	cli_teardown(&c);
	return rc;
}

static void test_oom_sweep_whole_command(void)
{
	long n;
	int rc = -ENOMEM;

	for (n = 1; n < 400 && rc != 0; n++) {
		test_alloc_fail_nth(n);
		rc = log_once();
		test_alloc_reset();
		ASSERT_TRUE(rc == 0 || rc == -ENOMEM);
	}
	ASSERT_EQ(rc, 0);
	cleanup();
}

const struct test_case cli_tests[] = {
	{ "args_parse", test_args_values_flags_and_positionals },
	{ "args_errors", test_args_errors },
	{ "args_help", test_args_help_is_printed_not_an_error },
	{ "exit_codes", test_exit_codes },
	{ "ticket_lifecycle", test_run_ticket_lifecycle_persists_to_file },
	{ "error_codes", test_run_reports_errors_with_right_codes },
	{ "corrupt_not_overwritten",
	  test_run_corrupt_file_is_reported_not_overwritten },
	{ "view_week", test_run_view_week_and_month },
	{ "oom_sweep_command", test_oom_sweep_whole_command },
	{ NULL, NULL },
};
