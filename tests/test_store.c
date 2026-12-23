/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "store.h"
#include "test.h"

#define PATH "tests_tmp_store.dat"
#define BAK  PATH ".bak"
#define TMP  PATH ".tmp"

static struct date mk(int y, int m, int d)
{
	struct date x = { y, m, d };

	return x;
}

static void cleanup(void)
{
	remove(PATH);
	remove(BAK);
	remove(TMP);
}

/* A store holding one of everything, with awkward characters. */
static void fill(struct store *st)
{
	const char *ids[] = { "ISW-1", "ISW-2" };
	struct ticket t;
	struct entry e;
	struct todo d;

	ASSERT_EQ(ticket_new(&t, "ISW-1", "Back\\slash \"q\"",
			     "Caf\xc3\xa9 epic", "a\\b", "", ST_DONE,
			     mk(2026, 12, 1)),
		  0);
	t.updated = mk(2026, 12, 5);
	t.resolved = mk(2026, 12, 4);
	ASSERT_EQ(ticket_add(st, &t), 0);
	ASSERT_EQ(ticket_new(&t, "ISW-2", "Plain", "", "x", "y", ST_OPEN,
			     mk(2026, 12, 2)),
		  0);
	ASSERT_EQ(ticket_add(st, &t), 0);
	ASSERT_EQ(entry_new(&e, mk(2026, 12, 23), 4, "Big win\nreally",
			    "line one\nline two\r\n\\n literal", ids, 2),
		  0);
	ASSERT_EQ(entry_add(st, &e), 0);
	ASSERT_EQ(entry_new(&e, mk(2026, 12, 23), 2, NULL, "second", NULL, 0),
		  0);
	ASSERT_EQ(entry_add(st, &e), 0);
	ASSERT_EQ(todo_new(&d, "buy \"milk\"", mk(2026, 12, 24), "ISW-2",
			   mk(2026, 12, 23)),
		  0);
	ASSERT_EQ(todo_add(st, &d, NULL), 0);
	ASSERT_EQ(todo_new(&d, "finished", mk(0, 0, 0), NULL, mk(2026, 12, 22)),
		  0);
	ASSERT_EQ(todo_add(st, &d, NULL), 0);
	ASSERT_EQ(todo_done(st, 2), 0);
}

static void test_save_load_roundtrip(void)
{
	struct store a, b;
	const struct ticket *t;
	const struct entry *e;

	store_init(&a);
	fill(&a);
	a.path = str_dup(PATH);
	ASSERT_NOT_NULL(a.path);
	ASSERT_EQ(store_save(&a), 0);

	store_init(&b);
	ASSERT_EQ(store_load(&b, PATH), 0);
	ASSERT_EQ(b.tickets.len, 2);
	ASSERT_EQ(b.entries.len, 2);
	ASSERT_EQ(b.todos.len, 2);
	t = ticket_find(&b, "ISW-1");
	ASSERT_STR_EQ(t->summary, "Back\\slash \"q\"");
	ASSERT_STR_EQ(t->epic, "Caf\xc3\xa9 epic");
	ASSERT_STR_EQ(t->assignee, "a\\b");
	ASSERT_EQ(t->status, ST_DONE);
	ASSERT_EQ(date_cmp(t->updated, mk(2026, 12, 5)), 0);
	ASSERT_EQ(date_cmp(t->resolved, mk(2026, 12, 4)), 0);
	e = vec_at(&b.entries, 0);
	ASSERT_STR_EQ(e->text, "line one\nline two\r\n\\n literal");
	ASSERT_STR_EQ(e->note, "Big win\nreally");
	ASSERT_TRUE(e->achievement);
	ASSERT_EQ(e->mood, 4);
	ASSERT_EQ(e->tickets.len, 2);
	ASSERT_TRUE(!((struct entry *)vec_at(&b.entries, 1))->achievement);
	ASSERT_STR_EQ(todo_find(&b, 1)->text, "buy \"milk\"");
	ASSERT_STR_EQ(todo_find(&b, 1)->ticket, "ISW-2");
	ASSERT_TRUE(todo_find(&b, 2)->done);
	ASSERT_EQ(b.next_todo, 3);

	store_free(&a);
	store_free(&b);
	cleanup();
}

static void test_file_is_lf_only_and_matches_documented_layout(void)
{
	struct store st;
	char *txt;

	store_init(&st);
	fill(&st);
	st.path = str_dup(PATH);
	ASSERT_EQ(store_save(&st), 0);
	txt = test_read_file(PATH);
	ASSERT_NOT_NULL(txt);
	ASSERT_TRUE(strchr(txt, '\r') == NULL);
	ASSERT_TRUE(strncmp(txt, "#worklog v1\nM\tnext_todo\t3\nT\tISW-1\t",
			    32) == 0);
	ASSERT_TRUE(strstr(txt, "L\t2026-12-23\t2\t0\t\tsecond\t\n") != NULL);
	ASSERT_TRUE(strstr(txt, "D\t1\t0\t2026-12-23\t2026-12-24\tISW-2\t"
				"buy \"milk\"\n") != NULL);
	free(txt);
	store_free(&st);
	cleanup();
}

static void test_second_save_keeps_backup_of_previous(void)
{
	struct store st;
	struct todo d;
	char *old, *bak;

	cleanup(); /* a failed earlier test may have left files behind */

	store_init(&st);
	st.path = str_dup(PATH);
	ASSERT_EQ(store_save(&st), 0);
	ASSERT_NULL(test_read_file(BAK)); /* nothing to back up yet */
	old = test_read_file(PATH);
	ASSERT_EQ(todo_new(&d, "later", mk(0, 0, 0), NULL, mk(2026, 1, 1)), 0);
	ASSERT_EQ(todo_add(&st, &d, NULL), 0);
	ASSERT_EQ(store_save(&st), 0);
	bak = test_read_file(BAK);
	ASSERT_STR_EQ(bak, old);
	ASSERT_NULL(test_read_file(TMP)); /* temp file renamed away */
	free(old);
	free(bak);
	store_free(&st);
	cleanup();
}

static void test_missing_file_gives_enoent_and_empty_store(void)
{
	struct store st;

	store_init(&st);
	ASSERT_EQ(store_load(&st, "tests_tmp_does_not_exist.dat"), -ENOENT);
	ASSERT_EQ(st.tickets.len + st.entries.len + st.todos.len, 0);
	ASSERT_STR_EQ(st.path, "tests_tmp_does_not_exist.dat");
	store_free(&st);
}

static void test_load_accepts_crlf_bom_blanks_and_comments(void)
{
	struct store st;

	ASSERT_EQ(test_write_file(
			  PATH, "\xEF\xBB\xBF#worklog v1\r\n"
				"\r\n"
				"# a hand written comment\r\n"
				"T\tISW-7\tCRLF ticket\t\topen\t\t\t2026-01-01"
				"\t2026-01-01\t\r\n"
				"D\t5\t0\t2026-01-01\t\t\tdo it\r\n"),
		  0);
	store_init(&st);
	ASSERT_EQ(store_load(&st, PATH), 0);
	ASSERT_STR_EQ(ticket_find(&st, "ISW-7")->summary, "CRLF ticket");
	ASSERT_STR_EQ(todo_find(&st, 5)->text, "do it");
	ASSERT_EQ(st.next_todo, 6); /* derived from the highest ID */
	store_free(&st);
	cleanup();
}

static void test_next_todo_survives_deleting_newest(void)
{
	struct store a, b;
	struct todo d;

	store_init(&a);
	a.path = str_dup(PATH);
	ASSERT_EQ(todo_new(&d, "x", mk(0, 0, 0), NULL, mk(2026, 1, 1)), 0);
	ASSERT_EQ(todo_add(&a, &d, NULL), 0);
	ASSERT_EQ(todo_rm(&a, 1), 0);
	ASSERT_EQ(store_save(&a), 0);
	store_init(&b);
	ASSERT_EQ(store_load(&b, PATH), 0);
	ASSERT_EQ(b.next_todo, 2); /* ID 1 is not handed out again */
	store_free(&a);
	store_free(&b);
	cleanup();
}

/* Load @content and expect a corrupt-file error mentioning @needle. */
static void expect_corrupt(const char *content, const char *needle)
{
	struct store st;

	ASSERT_EQ(test_write_file(PATH, content), 0);
	store_init(&st);
	ASSERT_EQ(store_load(&st, PATH), -EBADMSG);
	ASSERT_TRUE(strstr(st.errmsg, needle) != NULL);
	if (!strstr(st.errmsg, needle))
		fprintf(stderr, "    message was: %s\n", st.errmsg);
	ASSERT_EQ(st.tickets.len + st.entries.len + st.todos.len, 0);
	store_free(&st);
	cleanup();
}

static void test_corrupt_files_are_reported_with_line_numbers(void)
{
	expect_corrupt("", "empty");
	expect_corrupt("hello\n", "not a worklog file");
	expect_corrupt("#worklog v2\n", "newer");
	expect_corrupt("#worklog vx\n", "version");
	expect_corrupt("#worklog v1\nX\tfoo\n", "line 2: unknown record");
	expect_corrupt("#worklog v1\nD\t1\t0\t2026-01-01\t\t\n", "7 fields");
	expect_corrupt("#worklog v1\nD\t1\t0\t2026-13-01\t\t\tx\n",
		       "invalid date");
	expect_corrupt("#worklog v1\nD\t1\t2\t2026-01-01\t\t\tx\n", "flag");
	expect_corrupt("#worklog v1\nD\t1\t0\t2026-01-01\t\t\tbad\\q\n",
		       "escape");
	expect_corrupt("#worklog v1\nD\t1\t0\t2026-01-01\t\t\tx\n"
		       "D\t1\t0\t2026-01-01\t\t\ty\n",
		       "line 3: duplicate todo");
	expect_corrupt("#worklog v1\nL\t2026-01-01\t9\t0\t\tx\t\n", "mood");
	expect_corrupt("#worklog v1\nL\t2026-01-01\t3\t0\t\tx\tnot-an-id\n",
		       "invalid log");
	expect_corrupt("#worklog v1\nT\tISW-1\ts\t\tweird\t\t\t2026-01-01\t"
		       "2026-01-01\t\n",
		       "unknown status");
	expect_corrupt("#worklog v1\nT\tISW-1\ts\t\topen\t\t\t2026-01-01\t"
		       "2026-01-01\t\nT\tisw-1\ts\t\topen\t\t\t2026-01-01\t"
		       "2026-01-01\t\n",
		       "duplicate ticket");
	expect_corrupt("#worklog v1\nM\tnext_todo\tabc\n", "next_todo");
	expect_corrupt(
		"#worklog v1\n1\t2\t3\t4\t5\t6\t7\t8\t9\t10\t11\t12\t13\n",
		"too many");
}

static void test_unknown_meta_keys_are_ignored(void)
{
	struct store st;

	ASSERT_EQ(test_write_file(PATH, "#worklog v1\nM\tfuture_key\t1\n"), 0);
	store_init(&st);
	ASSERT_EQ(store_load(&st, PATH), 0);
	store_free(&st);
	cleanup();
}

static void test_save_errors(void)
{
	struct store st;

	store_init(&st);
	ASSERT_EQ(store_save(&st), -EINVAL); /* no path */
	st.path = str_dup("tests_tmp_no_such_dir/worklog.dat");
	ASSERT_TRUE(store_save(&st) < 0);
	store_free(&st);
}

static int load_once(void)
{
	struct store st;
	int rc;

	store_init(&st);
	rc = store_load(&st, PATH);
	store_free(&st);
	return rc;
}

static int save_once(const struct store *st)
{
	return store_save(st);
}

static void test_oom_sweep_load(void)
{
	struct store a;
	long n;
	int rc = -ENOMEM;

	store_init(&a);
	fill(&a);
	a.path = str_dup(PATH);
	ASSERT_EQ(store_save(&a), 0);
	store_free(&a);

	for (n = 1; n < 500 && rc != 0; n++) {
		test_alloc_fail_nth(n);
		rc = load_once();
		test_alloc_reset();
		ASSERT_TRUE(rc == 0 || rc == -ENOMEM);
	}
	ASSERT_EQ(rc, 0);
	ASSERT_TRUE(n > 20); /* many allocation points were swept */
	cleanup();
}

static void test_oom_sweep_save_leaves_no_temp_file(void)
{
	struct store st;
	long n;
	int rc = -ENOMEM;

	store_init(&st);
	fill(&st);
	st.path = str_dup(PATH);
	for (n = 1; n < 500 && rc != 0; n++) {
		test_alloc_fail_nth(n);
		rc = save_once(&st);
		test_alloc_reset();
		ASSERT_TRUE(rc == 0 || rc == -ENOMEM);
		ASSERT_NULL(test_read_file(TMP));
	}
	ASSERT_EQ(rc, 0);
	store_free(&st);
	cleanup();
}

const struct test_case store_tests[] = {
	{ "roundtrip", test_save_load_roundtrip },
	{ "file_layout_lf_only",
	  test_file_is_lf_only_and_matches_documented_layout },
	{ "backup_kept", test_second_save_keeps_backup_of_previous },
	{ "missing_file", test_missing_file_gives_enoent_and_empty_store },
	{ "crlf_bom_comments", test_load_accepts_crlf_bom_blanks_and_comments },
	{ "next_todo_survives", test_next_todo_survives_deleting_newest },
	{ "corrupt_files", test_corrupt_files_are_reported_with_line_numbers },
	{ "unknown_meta_ignored", test_unknown_meta_keys_are_ignored },
	{ "save_errors", test_save_errors },
	{ "oom_sweep_load", test_oom_sweep_load },
	{ "oom_sweep_save", test_oom_sweep_save_leaves_no_temp_file },
	{ NULL, NULL },
};
