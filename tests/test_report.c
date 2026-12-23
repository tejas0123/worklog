/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "report.h"
#include "test.h"

#define PATH "tests_tmp_report.txt"

static const struct date today = { 2026, 12, 23 };

static struct date mk(int y, int m, int d)
{
	struct date x = { y, m, d };

	return x;
}

static void add_ticket(struct store *st, const char *id, const char *summary,
		       const char *epic, enum status s, struct date resolved)
{
	struct ticket t;

	ASSERT_EQ(ticket_new(&t, id, summary, epic, "alice", "bob", s,
			     mk(2026, 10, 1)),
		  0);
	t.updated = date_is_set(resolved) ? resolved : mk(2026, 12, 1);
	t.resolved = resolved;
	ASSERT_EQ(ticket_add(st, &t), 0);
}

static void add_entry(struct store *st, struct date d, int mood,
		      const char *ach, const char *text, const char *ticket)
{
	struct entry e;

	ASSERT_EQ(entry_new(&e, d, mood, ach, text, ticket ? &ticket : NULL,
			    ticket ? 1 : 0),
		  0);
	ASSERT_EQ(entry_add(st, &e), 0);
}

static void add_todo(struct store *st, const char *text, struct date due,
		     const char *ticket, struct date created, bool done)
{
	struct todo t;
	unsigned long id;

	ASSERT_EQ(todo_new(&t, text, due, ticket, created), 0);
	ASSERT_EQ(todo_add(st, &t, &id), 0);
	if (done)
		ASSERT_EQ(todo_done(st, id), 0);
}

static void fixture(struct store *st)
{
	struct date none = { 0, 0, 0 };

	store_init(st);
	add_ticket(st, "ISW-1", "Fix login", "Auth", ST_DONE, mk(2026, 11, 10));
	add_ticket(st, "ISW-2", "Dark mode", "UI", ST_OPEN, none);
	add_ticket(st, "ISW-10", "Rotate keys", "auth", ST_DONE,
		   mk(2026, 12, 2));
	add_ticket(st, "ISW-3", "Old idea", "", ST_CANCELED, mk(2026, 12, 3));
	add_entry(st, mk(2026, 12, 23), 4, "Shipped login fix",
		  "Fixed redirect\nadded test", "ISW-1");
	add_entry(st, mk(2026, 12, 23), 3, NULL, "standup", NULL);
	add_entry(st, mk(2026, 12, 22), 5, NULL, "yesterday", NULL);
	add_todo(st, "Write notes", mk(2026, 12, 24), "ISW-2", today, false);
	add_todo(st, "Old", none, NULL, mk(2026, 12, 22), true);
	add_todo(st, "Overdue", mk(2026, 12, 20), NULL, mk(2026, 12, 18),
		 false);
}

static struct store *cur_st;
static void *cur_arg;

static char *capture(int (*fn)(const struct out *), bool color, int *rc)
{
	struct out o;
	char *txt;

	*rc = -EIO;
	o.fp = fopen(PATH, "wb");
	o.color = color;
	if (!o.fp)
		return NULL;
	*rc = fn(&o);
	fclose(o.fp);
	txt = test_read_file(PATH);
	remove(PATH);
	return txt;
}

static int run_tickets(const struct out *o)
{
	struct ticket_filter f = { .status = -1 };
	struct vec v;
	int err;

	vec_init(&v, sizeof(void *));
	err = ticket_select(cur_st, &f, &v);
	if (!err)
		err = report_tickets(o, &v);
	vec_free(&v);
	return err;
}

static int run_todos(const struct out *o)
{
	struct vec v;
	int err;

	vec_init(&v, sizeof(void *));
	err = todo_select(cur_st, false, &v);
	if (!err)
		err = report_todos(o, &v, today);
	vec_free(&v);
	return err;
}

static int run_summary(const struct out *o)
{
	return report_summary(o, cur_st, today);
}

static int run_day(const struct out *o)
{
	return report_day(o, cur_st, *(struct date *)cur_arg);
}

static int run_range(const struct out *o)
{
	return report_range(o, cur_st, mk(2026, 12, 21), mk(2026, 12, 27));
}

static int run_ticket(const struct out *o)
{
	return report_ticket(o, ticket_find(cur_st, "ISW-1"));
}

static void test_ticket_table_aligned_and_sorted(void)
{
	struct store st;
	char *txt;
	int rc;

	fixture(&st);
	cur_st = &st;
	txt = capture(run_tickets, false, &rc);
	ASSERT_EQ(rc, 0);
	ASSERT_STR_EQ(
		txt,
		"ID      Status    Epic  Summary      Assignee  Updated\n"
		"------  --------  ----  -----------  --------  ----------\n"
		"ISW-1   Done      Auth  Fix login    alice     2026-11-10\n"
		"ISW-2   Open      UI    Dark mode    alice     2026-12-01\n"
		"ISW-3   Canceled        Old idea     alice     2026-12-03\n"
		"ISW-10  Done      auth  Rotate keys  alice     2026-12-02\n"
		"\n4 tickets\n");
	free(txt);
	store_free(&st);
}

static void test_table_color_only_when_asked(void)
{
	struct store st;
	char *plain, *colored;
	int rc;

	fixture(&st);
	cur_st = &st;
	plain = capture(run_tickets, false, &rc);
	colored = capture(run_tickets, true, &rc);
	ASSERT_TRUE(strchr(plain, '\x1b') == NULL);
	ASSERT_TRUE(strstr(colored, "\x1b[32mDone\x1b[0m") != NULL);
	free(plain);
	free(colored);
	store_free(&st);
}

static void test_table_utf8_alignment_and_truncation(void)
{
	struct store st;
	struct ticket t;
	char *txt, *line2;
	char longs[100];
	int rc;

	store_init(&st);
	ASSERT_EQ(ticket_new(&t, "ISW-1", "caf\xc3\xa9", "", "", "", ST_OPEN,
			     today),
		  0);
	ASSERT_EQ(ticket_add(&st, &t), 0);
	memset(longs, 'x', 80);
	longs[80] = '\0';
	ASSERT_EQ(ticket_new(&t, "ISW-2", longs, "", "", "", ST_OPEN, today),
		  0);
	ASSERT_EQ(ticket_add(&st, &t), 0);
	cur_st = &st;
	txt = capture(run_tickets, false, &rc);
	/* "caf\xc3\xa9" is 4 columns, so the Updated column starts at the same
	 * offset in both rows even though the byte lengths differ. */
	ASSERT_TRUE(strstr(txt, "caf\xc3\xa9  ") != NULL);
	line2 = strstr(txt, "ISW-2");
	ASSERT_TRUE(strstr(line2, "xxx...") != NULL);
	ASSERT_TRUE(strstr(line2, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
				  "xxxxxxxxx") == NULL);
	free(txt);
	store_free(&st);
}

static void test_empty_tables(void)
{
	struct store st;
	char *txt;
	int rc;

	store_init(&st);
	cur_st = &st;
	txt = capture(run_tickets, false, &rc);
	ASSERT_STR_EQ(txt, "No tickets found.\n");
	free(txt);
	txt = capture(run_todos, false, &rc);
	ASSERT_STR_EQ(txt, "No TODOs.\n");
	free(txt);
	store_free(&st);
}

static void test_todo_table(void)
{
	struct store st;
	char *txt, *col;
	int rc;

	fixture(&st);
	cur_st = &st;
	txt = capture(run_todos, false, &rc);
	ASSERT_STR_EQ(txt, "ID  Done  Due         Ticket  Text\n"
			   "--  ----  ----------  ------  -----------\n"
			   " 3  [ ]   2026-12-20          Overdue\n"
			   " 1  [ ]   2026-12-24  ISW-2   Write notes\n"
			   " 2  [x]                       Old\n");
	free(txt);
	col = capture(run_todos, true, &rc);
	ASSERT_TRUE(strstr(col, "\x1b[31m2026-12-20\x1b[0m") != NULL);
	free(col);
	store_free(&st);
}

static void test_ticket_detail(void)
{
	struct store st;
	char *txt;
	int rc;

	fixture(&st);
	cur_st = &st;
	txt = capture(run_ticket, false, &rc);
	ASSERT_STR_EQ(txt, "ID          ISW-1\n"
			   "Summary     Fix login\n"
			   "Epic        Auth\n"
			   "Status      Done\n"
			   "Assignee    alice\n"
			   "Reporter    bob\n"
			   "Created     2026-10-01\n"
			   "Updated     2026-11-10\n"
			   "Resolved    2026-11-10\n");
	free(txt);
	store_free(&st);
}

static void test_day_view(void)
{
	struct store st;
	struct date d = today;
	char *txt;
	int rc;

	fixture(&st);
	cur_st = &st;
	cur_arg = &d;
	txt = capture(run_day, false, &rc);
	ASSERT_STR_EQ(txt,
		      "== Wednesday 2026-12-23 ==\n"
		      "  #1   mood 4/5  * achievement\n"
		      "      Fixed redirect\n"
		      "      added test\n"
		      "      Achievement: Shipped login fix\n"
		      "      Tickets: ISW-1\n"
		      "  #2   mood 3/5\n"
		      "      standup\n"
		      "  TODOs\n"
		      "    [ ] 1  Write notes  (due 2026-12-24)  [ISW-2]\n");
	free(txt);
	d = mk(2026, 12, 24); /* only a TODO due that day */
	txt = capture(run_day, false, &rc);
	ASSERT_TRUE(strstr(txt, "== Thursday 2026-12-24 ==\n  TODOs\n") !=
		    NULL);
	free(txt);
	d = mk(2026, 1, 1);
	txt = capture(run_day, false, &rc);
	ASSERT_STR_EQ(txt, "Nothing logged for 2026-01-01.\n");
	free(txt);
	store_free(&st);
}

static void test_range_view_skips_empty_days(void)
{
	struct store st;
	char *txt;
	int rc;

	fixture(&st);
	cur_st = &st;
	txt = capture(run_range, false, &rc);
	ASSERT_TRUE(strstr(txt, "== Tuesday 2026-12-22 ==") != NULL);
	ASSERT_TRUE(strstr(txt, "== Wednesday 2026-12-23 ==") != NULL);
	ASSERT_TRUE(strstr(txt, "== Thursday 2026-12-24 ==") != NULL);
	ASSERT_TRUE(strstr(txt, "2026-12-21") == NULL);
	ASSERT_TRUE(strstr(txt, "2026-12-25") == NULL);
	free(txt);
	store_free(&st);
}

static void test_summary_numbers(void)
{
	struct store st;
	struct summary s;
	const struct epic_count *e;
	const struct month_count *m;

	fixture(&st);
	ASSERT_EQ(summary_compute(&st, today, &s), 0);
	ASSERT_EQ(s.tickets, 4);
	ASSERT_EQ(s.by_status[ST_DONE], 2);
	ASSERT_EQ(s.by_status[ST_OPEN], 1);
	ASSERT_EQ(s.by_status[ST_CANCELED], 1);
	ASSERT_EQ(s.by_status[ST_PROGRESS], 0);
	ASSERT_EQ(s.epics.len, 3); /* Auth+auth merge, UI, (no epic) */
	e = vec_at(&s.epics, 0);
	ASSERT_STR_EQ(e->name, "Auth");
	ASSERT_EQ(e->n, 2);
	ASSERT_EQ(s.months.len, 2); /* canceled ticket is not "resolved" */
	m = vec_at(&s.months, 0);
	ASSERT_EQ(m->m, 11);
	m = vec_at(&s.months, 1);
	ASSERT_EQ(m->m, 12);
	ASSERT_EQ(m->n, 1);
	ASSERT_EQ(s.entries, 3);
	ASSERT_EQ(s.days_logged, 2);
	ASSERT_EQ(s.achievements, 1);
	ASSERT_EQ(s.streak, 2);
	ASSERT_EQ(s.open_todos, 2);
	summary_free(&s);
	store_free(&st);
}

static size_t streak_with(const struct date *days, size_t n)
{
	struct store st;
	struct summary s;
	size_t i, streak;

	store_init(&st);
	for (i = 0; i < n; i++)
		add_entry(&st, days[i], 3, NULL, "x", NULL);
	if (summary_compute(&st, today, &s))
		return (size_t)-1;
	streak = s.streak;
	summary_free(&s);
	store_free(&st);
	return streak;
}

static void test_streak_rules(void)
{
	struct date a[] = { { 2026, 12, 23 },
			    { 2026, 12, 22 },
			    { 2026, 12, 21 },
			    { 2026, 12, 19 } };
	struct date b[] = { { 2026, 12, 22 }, { 2026, 12, 21 } };
	struct date c[] = { { 2026, 12, 20 } };
	struct date d[] = { { 2026, 12, 23 },
			    { 2026, 12, 24 },
			    { 2026, 12, 23 } };

	ASSERT_EQ(streak_with(a, 4), 3); /* gap on the 20th ends it */
	ASSERT_EQ(streak_with(b, 2), 2); /* nothing today yet: from yesterday */
	ASSERT_EQ(streak_with(c, 1), 0); /* too old */
	ASSERT_EQ(streak_with(d, 3), 1); /* future days and repeats ignored */
	ASSERT_EQ(streak_with(a, 0), 0);
}

static void test_summary_report_text(void)
{
	struct store st;
	char *txt;
	int rc;

	fixture(&st);
	cur_st = &st;
	txt = capture(run_summary, false, &rc);
	ASSERT_EQ(rc, 0);
	ASSERT_TRUE(strstr(txt, "Worklog summary (2026-12-23)") != NULL);
	ASSERT_TRUE(
		strstr(txt,
		       "Done            2  ##############################") !=
		NULL);
	ASSERT_TRUE(strstr(txt, "  Auth      ") != NULL);
	ASSERT_TRUE(strstr(txt, "     2\n  (no epic)") != NULL);
	ASSERT_TRUE(strstr(txt, "  2026-11     1  ###############") != NULL);
	ASSERT_TRUE(strstr(txt, "Current streak       2 days\n") != NULL);
	free(txt);
	store_free(&st);
}

static int run_brag(const struct out *o)
{
	return report_brag(cur_st, o->fp, today);
}

static void test_brag_groups_by_epic_and_month(void)
{
	struct store st;
	char *txt;
	int rc;

	fixture(&st);
	cur_st = &st;
	txt = capture(run_brag, false, &rc);
	ASSERT_EQ(rc, 0);
	ASSERT_STR_EQ(
		txt, "# Brag document\n\nGenerated on 2026-12-23.\n"
		     "\n## Auth\n"
		     "\n### 2026-11\n\n"
		     "- 2026-11-10 - Resolved: **ISW-1** - Fix login\n"
		     "\n### 2026-12\n\n"
		     "- 2026-12-02 - Resolved: **ISW-10** - Rotate keys\n"
		     "- 2026-12-23 - Achievement: Shipped login fix (ISW-1)\n");
	free(txt);
	store_free(&st);
}

static void test_brag_empty_store(void)
{
	struct store st;
	char *txt;
	int rc;

	store_init(&st);
	cur_st = &st;
	txt = capture(run_brag, false, &rc);
	ASSERT_TRUE(strstr(txt, "_Nothing to show yet._") != NULL);
	free(txt);
	store_free(&st);
}

static void test_brag_unlinked_achievement_goes_under_no_epic(void)
{
	struct store st;
	char *txt;
	int rc;

	store_init(&st);
	add_entry(&st, mk(2026, 3, 4), 5, "Gave a talk\nto the team", "text",
		  NULL);
	cur_st = &st;
	txt = capture(run_brag, false, &rc);
	ASSERT_TRUE(strstr(txt, "## No epic\n\n### 2026-03\n\n") != NULL);
	ASSERT_TRUE(strstr(txt, "Achievement: Gave a talk to the team\n") !=
		    NULL);
	free(txt);
	store_free(&st);
}

static void test_oom_sweeps(void)
{
	static int (*const fns[])(const struct out *) = {
		run_tickets, run_todos, run_summary, run_range, run_brag,
	};
	struct store st;
	size_t i;
	long n;
	int rc;

	fixture(&st);
	cur_st = &st;
	for (i = 0; i < ARRAY_SIZE(fns); i++) {
		rc = -ENOMEM;
		for (n = 1; n < 300 && rc != 0; n++) {
			struct out o = { fopen(PATH, "wb"), false };

			test_alloc_fail_nth(n);
			rc = fns[i](&o);
			test_alloc_reset();
			fclose(o.fp);
			ASSERT_TRUE(rc == 0 || rc == -ENOMEM);
		}
		ASSERT_EQ(rc, 0);
	}
	remove(PATH);
	store_free(&st);
}

const struct test_case report_tests[] = {
	{ "ticket_table", test_ticket_table_aligned_and_sorted },
	{ "color_only_when_asked", test_table_color_only_when_asked },
	{ "utf8_alignment_truncation",
	  test_table_utf8_alignment_and_truncation },
	{ "empty_tables", test_empty_tables },
	{ "todo_table", test_todo_table },
	{ "ticket_detail", test_ticket_detail },
	{ "day_view", test_day_view },
	{ "range_view", test_range_view_skips_empty_days },
	{ "summary_numbers", test_summary_numbers },
	{ "streak_rules", test_streak_rules },
	{ "summary_text", test_summary_report_text },
	{ "brag_grouping", test_brag_groups_by_epic_and_month },
	{ "brag_empty", test_brag_empty_store },
	{ "brag_no_epic", test_brag_unlinked_achievement_goes_under_no_epic },
	{ "oom_sweeps", test_oom_sweeps },
	{ NULL, NULL },
};
