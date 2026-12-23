/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "store.h"
#include "test.h"

static const struct date today = { 2026, 12, 23 };
static const struct date earlier = { 2026, 11, 2 };

/* Build and add a ticket, asserting success (helper for the tests). */
static void add(struct store *st, const char *id, const char *summary,
		const char *epic, enum status status)
{
	struct ticket t;

	ASSERT_EQ(ticket_new(&t, id, summary, epic, "alice", "bob", status,
			     earlier),
		  0);
	ASSERT_EQ(ticket_add(st, &t), 0);
}

static void test_status_names_and_parse(void)
{
	enum status s;

	ASSERT_STR_EQ(status_name(ST_PROGRESS), "In Progress");
	ASSERT_STR_EQ(status_token(ST_PROGRESS), "in-progress");
	ASSERT_EQ(status_parse("open", &s), 0);
	ASSERT_EQ(s, ST_OPEN);
	ASSERT_EQ(status_parse("In Progress", &s), 0);
	ASSERT_EQ(s, ST_PROGRESS);
	ASSERT_EQ(status_parse("IN_PROGRESS", &s), 0);
	ASSERT_EQ(s, ST_PROGRESS);
	ASSERT_EQ(status_parse("Cancelled", &s), 0);
	ASSERT_EQ(s, ST_CANCELED);
	ASSERT_EQ(status_parse("done", &s), 0);
	ASSERT_EQ(s, ST_DONE);
	ASSERT_EQ(status_parse("finished", &s), -EINVAL);
	ASSERT_EQ(status_parse("", &s), -EINVAL);
}

static void test_status_from_text_maps_jira_names(void)
{
	ASSERT_EQ(status_from_text("To Do"), ST_OPEN);
	ASSERT_EQ(status_from_text("Backlog"), ST_OPEN);
	ASSERT_EQ(status_from_text("In Review"), ST_PROGRESS);
	ASSERT_EQ(status_from_text("In Development"), ST_PROGRESS);
	ASSERT_EQ(status_from_text("Closed"), ST_DONE);
	ASSERT_EQ(status_from_text("Resolved"), ST_DONE);
	ASSERT_EQ(status_from_text("Won't Do"), ST_CANCELED);
	ASSERT_EQ(status_from_text("Closed - Won't Fix"), ST_CANCELED);
}

static void test_id_validation(void)
{
	ASSERT_TRUE(ticket_id_valid("ISW-95080"));
	ASSERT_TRUE(ticket_id_valid("a1_b-7"));
	ASSERT_TRUE(!ticket_id_valid(""));
	ASSERT_TRUE(!ticket_id_valid("ISW"));
	ASSERT_TRUE(!ticket_id_valid("ISW-"));
	ASSERT_TRUE(!ticket_id_valid("-123"));
	ASSERT_TRUE(!ticket_id_valid("1SW-123"));
	ASSERT_TRUE(!ticket_id_valid("ISW-12a"));
	ASSERT_TRUE(!ticket_id_valid("ISW-1,ISW-2"));
	ASSERT_TRUE(!ticket_id_valid("ISW-123456789012345678901234567890123"));
}

static void test_id_ordering_is_numeric(void)
{
	ASSERT_TRUE(ticket_cmp_id("ISW-9", "ISW-10") < 0);
	ASSERT_TRUE(ticket_cmp_id("ISW-10", "ISW-9") > 0);
	ASSERT_TRUE(ticket_cmp_id("ABC-5", "ISW-1") < 0);
	ASSERT_TRUE(ticket_cmp_id("isw-5", "ISW-5") == 0);
}

static void test_new_sets_fields_and_dates(void)
{
	struct ticket t;

	ASSERT_EQ(ticket_new(&t, "isw-1", "Fix it", NULL, "", "bob", ST_OPEN,
			     today),
		  0);
	ASSERT_STR_EQ(t.id, "ISW-1");
	ASSERT_STR_EQ(t.epic, "");
	ASSERT_STR_EQ(t.reporter, "bob");
	ASSERT_EQ(date_cmp(t.created, today), 0);
	ASSERT_EQ(date_cmp(t.updated, today), 0);
	ASSERT_TRUE(!date_is_set(t.resolved));
	ticket_free(&t);

	ASSERT_EQ(ticket_new(&t, "ISW-2", "Done already", "", "", "", ST_DONE,
			     today),
		  0);
	ASSERT_EQ(date_cmp(t.resolved, today), 0);
	ticket_free(&t);
}

static void test_new_rejects_bad_input(void)
{
	struct ticket t;
	char big[300];

	memset(big, 'x', sizeof(big) - 1);
	big[sizeof(big) - 1] = '\0';
	ASSERT_EQ(ticket_new(&t, "bad", "s", "", "", "", ST_OPEN, today),
		  -EINVAL);
	ASSERT_EQ(ticket_new(&t, "ISW-1", "", "", "", "", ST_OPEN, today),
		  -EINVAL);
	ASSERT_EQ(ticket_new(&t, "ISW-1", "s", big, "", "", ST_OPEN, today),
		  -EINVAL);
	ASSERT_EQ(ticket_new(&t, "ISW-1", "multi\nline", "", "", "", ST_OPEN,
			     today),
		  -EINVAL);
	ASSERT_EQ(ticket_new(&t, "ISW-1", "s", "", "", "", ST_COUNT, today),
		  -EINVAL);
}

static void test_add_find_and_duplicates(void)
{
	struct store st;
	struct ticket dup;

	store_init(&st);
	add(&st, "ISW-1", "First", "Epic A", ST_OPEN);
	ASSERT_EQ(
		ticket_new(&dup, "isw-1", "Again", "", "", "", ST_OPEN, today),
		0);
	ASSERT_EQ(ticket_add(&st, &dup), -EEXIST); /* consumed, no leak */
	ASSERT_EQ(st.tickets.len, 1);
	ASSERT_NOT_NULL(ticket_find(&st, "isw-1"));
	ASSERT_STR_EQ(ticket_find(&st, "ISW-1")->summary, "First");
	ASSERT_NULL(ticket_find(&st, "ISW-2"));
	store_free(&st);
}

static void test_edit_changes_only_given_fields(void)
{
	struct store st;
	struct ticket_patch p = { .status = -1 };
	const struct ticket *t;

	store_init(&st);
	add(&st, "ISW-1", "First", "Epic A", ST_OPEN);
	p.summary = "Renamed";
	p.assignee = "carol";
	ASSERT_EQ(ticket_edit(&st, "isw-1", &p, today), 0);
	t = ticket_find(&st, "ISW-1");
	ASSERT_STR_EQ(t->summary, "Renamed");
	ASSERT_STR_EQ(t->assignee, "carol");
	ASSERT_STR_EQ(t->epic, "Epic A");
	ASSERT_STR_EQ(t->reporter, "bob");
	ASSERT_EQ(date_cmp(t->updated, today), 0);
	ASSERT_EQ(date_cmp(t->created, earlier), 0);
	store_free(&st);
}

static void test_edit_status_drives_resolved(void)
{
	struct store st;
	struct ticket_patch p = { .status = ST_DONE };
	const struct ticket *t;

	store_init(&st);
	add(&st, "ISW-1", "First", "", ST_OPEN);
	ASSERT_EQ(ticket_edit(&st, "ISW-1", &p, today), 0);
	t = ticket_find(&st, "ISW-1");
	ASSERT_EQ(t->status, ST_DONE);
	ASSERT_EQ(date_cmp(t->resolved, today), 0);

	p.status = ST_PROGRESS; /* reopen clears it */
	ASSERT_EQ(ticket_edit(&st, "ISW-1", &p, today), 0);
	t = ticket_find(&st, "ISW-1");
	ASSERT_TRUE(!date_is_set(t->resolved));

	p.status = ST_CANCELED;
	p.resolved = earlier; /* explicit date wins */
	ASSERT_EQ(ticket_edit(&st, "ISW-1", &p, today), 0);
	t = ticket_find(&st, "ISW-1");
	ASSERT_EQ(date_cmp(t->resolved, earlier), 0);
	store_free(&st);
}

static void test_edit_errors_change_nothing(void)
{
	struct store st;
	struct ticket_patch p = { .status = -1 };
	const struct ticket *t;

	store_init(&st);
	add(&st, "ISW-1", "First", "", ST_OPEN);
	ASSERT_EQ(ticket_edit(&st, "ISW-9", &p, today), -ENOENT);
	p.summary = "";
	ASSERT_EQ(ticket_edit(&st, "ISW-1", &p, today), -EINVAL);
	p.summary = NULL;
	p.resolved = today; /* cannot resolve an open ticket */
	ASSERT_EQ(ticket_edit(&st, "ISW-1", &p, today), -EINVAL);
	p.resolved = (struct date){ 0, 0, 0 };
	p.status = 99;
	ASSERT_EQ(ticket_edit(&st, "ISW-1", &p, today), -EINVAL);
	p.status = -1;
	p.epic = "bad\tepic";
	ASSERT_EQ(ticket_edit(&st, "ISW-1", &p, today), -EINVAL);
	t = ticket_find(&st, "ISW-1");
	ASSERT_STR_EQ(t->summary, "First");
	ASSERT_EQ(date_cmp(t->updated, earlier), 0);
	store_free(&st);
}

static void test_rm(void)
{
	struct store st;

	store_init(&st);
	add(&st, "ISW-1", "a", "", ST_OPEN);
	add(&st, "ISW-2", "b", "", ST_OPEN);
	ASSERT_EQ(ticket_rm(&st, "isw-1"), 0);
	ASSERT_EQ(st.tickets.len, 1);
	ASSERT_NULL(ticket_find(&st, "ISW-1"));
	ASSERT_NOT_NULL(ticket_find(&st, "ISW-2"));
	ASSERT_EQ(ticket_rm(&st, "ISW-1"), -ENOENT);
	store_free(&st);
}

static void fill(struct store *st)
{
	add(st, "ISW-10", "Login page crash", "Auth", ST_PROGRESS);
	add(st, "ISW-9", "Add dark mode", "UI", ST_OPEN);
	add(st, "ISW-11", "Rotate keys", "auth", ST_DONE);
	add(st, "ABC-1", "Write docs", "", ST_CANCELED);
}

static void test_select_filters_and_sorts(void)
{
	struct store st;
	struct vec v;
	struct ticket_filter f = { .status = -1 };
	const struct ticket *t;

	store_init(&st);
	fill(&st);

	vec_init(&v, sizeof(t));
	ASSERT_EQ(ticket_select(&st, &f, &v), 0);
	ASSERT_EQ(v.len, 4);
	t = *(const struct ticket **)vec_at(&v, 0);
	ASSERT_STR_EQ(t->id, "ABC-1");
	t = *(const struct ticket **)vec_at(&v, 1);
	ASSERT_STR_EQ(t->id, "ISW-9");
	t = *(const struct ticket **)vec_at(&v, 2);
	ASSERT_STR_EQ(t->id, "ISW-10");
	vec_free(&v);

	f.status = ST_DONE;
	ASSERT_EQ(ticket_select(&st, &f, &v), 0);
	ASSERT_EQ(v.len, 1);
	vec_free(&v);

	f.status = -1;
	f.epic = "AUTH"; /* case-insensitive: matches Auth and auth */
	ASSERT_EQ(ticket_select(&st, &f, &v), 0);
	ASSERT_EQ(v.len, 2);
	vec_free(&v);
	store_free(&st);
}

static void test_select_keyword_search(void)
{
	struct store st;
	struct vec v;
	struct ticket_filter f = { .status = -1 };

	store_init(&st);
	fill(&st);
	vec_init(&v, sizeof(void *));

	f.keyword = "LOGIN"; /* summary, any case */
	ASSERT_EQ(ticket_select(&st, &f, &v), 0);
	ASSERT_EQ(v.len, 1);
	vec_free(&v);
	f.keyword = "isw-1"; /* id: ISW-10 and ISW-11 */
	ASSERT_EQ(ticket_select(&st, &f, &v), 0);
	ASSERT_EQ(v.len, 2);
	vec_free(&v);
	f.keyword = "alice"; /* assignee: all four */
	ASSERT_EQ(ticket_select(&st, &f, &v), 0);
	ASSERT_EQ(v.len, 4);
	vec_free(&v);
	f.keyword = "no such thing";
	ASSERT_EQ(ticket_select(&st, &f, &v), 0);
	ASSERT_EQ(v.len, 0);
	vec_free(&v);

	f.keyword = "auth";
	f.status = ST_DONE; /* filters combine with AND */
	ASSERT_EQ(ticket_select(&st, &f, &v), 0);
	ASSERT_EQ(v.len, 1);
	vec_free(&v);
	store_free(&st);
}

/* Out-of-memory sweep: every allocation point must fail cleanly. */
static int make_and_add(struct store *st)
{
	struct ticket t;
	int err = ticket_new(&t, "ISW-5", "Summary", "Epic", "a", "b", ST_OPEN,
			     today);

	if (err)
		return err;
	return ticket_add(st, &t);
}

static void test_oom_in_new_and_add(void)
{
	struct store st;
	long n;
	int rc = -ENOMEM;

	for (n = 1; n < 100 && rc != 0; n++) {
		store_init(&st);
		test_alloc_fail_nth(n);
		rc = make_and_add(&st);
		test_alloc_reset();
		ASSERT_TRUE(rc == 0 || rc == -ENOMEM);
		ASSERT_EQ(st.tickets.len, rc == 0 ? 1 : 0);
		store_free(&st);
	}
	ASSERT_EQ(rc, 0);
	ASSERT_TRUE(n > 5); /* several allocation points were exercised */
}

static void test_oom_in_edit_leaves_ticket_intact(void)
{
	struct store st;
	struct ticket_patch p = { .status = ST_DONE };
	long n;
	int rc = -ENOMEM;

	p.summary = "New summary";
	p.epic = "New epic";
	p.assignee = "x";
	p.reporter = "y";
	store_init(&st);
	add(&st, "ISW-1", "Old", "E", ST_OPEN);
	for (n = 1; n < 50 && rc != 0; n++) {
		test_alloc_fail_nth(n);
		rc = ticket_edit(&st, "ISW-1", &p, today);
		test_alloc_reset();
		if (rc) {
			ASSERT_EQ(rc, -ENOMEM);
			ASSERT_STR_EQ(ticket_find(&st, "ISW-1")->summary,
				      "Old");
			ASSERT_EQ(ticket_find(&st, "ISW-1")->status, ST_OPEN);
		}
	}
	ASSERT_EQ(rc, 0);
	ASSERT_STR_EQ(ticket_find(&st, "ISW-1")->summary, "New summary");
	store_free(&st);
}

const struct test_case ticket_tests[] = {
	{ "status_names_and_parse", test_status_names_and_parse },
	{ "status_from_text", test_status_from_text_maps_jira_names },
	{ "id_validation", test_id_validation },
	{ "id_ordering", test_id_ordering_is_numeric },
	{ "new_sets_fields", test_new_sets_fields_and_dates },
	{ "new_rejects_bad_input", test_new_rejects_bad_input },
	{ "add_find_duplicates", test_add_find_and_duplicates },
	{ "edit_only_given_fields", test_edit_changes_only_given_fields },
	{ "edit_status_resolved", test_edit_status_drives_resolved },
	{ "edit_errors_change_nothing", test_edit_errors_change_nothing },
	{ "rm", test_rm },
	{ "select_filters_sorts", test_select_filters_and_sorts },
	{ "select_keyword", test_select_keyword_search },
	{ "oom_new_add", test_oom_in_new_and_add },
	{ "oom_edit", test_oom_in_edit_leaves_ticket_intact },
	{ NULL, NULL },
};
