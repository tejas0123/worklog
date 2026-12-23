/* SPDX-License-Identifier: MIT */
#include <errno.h>

#include "store.h"
#include "test.h"

static struct date mk(int y, int m, int d)
{
	struct date x = { y, m, d };

	return x;
}

static const struct date none = { 0, 0, 0 };

static void add(struct store *st, unsigned long *id, const char *text,
		struct date due, const char *ticket, struct date created)
{
	struct todo t;

	ASSERT_EQ(todo_new(&t, text, due, ticket, created), 0);
	ASSERT_EQ(todo_add(st, &t, id), 0);
}

static void test_ids_are_sequential_and_never_reused(void)
{
	struct store st;
	unsigned long a, b, c;

	store_init(&st);
	add(&st, &a, "a", none, NULL, mk(2026, 1, 1));
	add(&st, &b, "b", none, NULL, mk(2026, 1, 1));
	ASSERT_EQ(b, a + 1);
	ASSERT_EQ(todo_rm(&st, b), 0);
	add(&st, &c, "c", none, NULL, mk(2026, 1, 1));
	ASSERT_EQ(c, b + 1);
	store_free(&st);
}

static void test_new_validates(void)
{
	struct todo t;
	struct date today = mk(2026, 1, 1);

	ASSERT_EQ(todo_new(&t, "", none, NULL, today), -EINVAL);
	ASSERT_EQ(todo_new(&t, "x", mk(2026, 2, 30), NULL, today), -EINVAL);
	ASSERT_EQ(todo_new(&t, "x", none, "nope", today), -EINVAL);
	ASSERT_EQ(todo_new(&t, "x", none, "isw-4", today), 0);
	ASSERT_STR_EQ(t.ticket, "ISW-4");
	ASSERT_STR_EQ(t.text, "x");
	todo_free(&t);
}

static void test_done_is_idempotent_and_checks_id(void)
{
	struct store st;
	unsigned long id;

	store_init(&st);
	add(&st, &id, "a", none, NULL, mk(2026, 1, 1));
	ASSERT_TRUE(!todo_find(&st, id)->done);
	ASSERT_EQ(todo_done(&st, id), 0);
	ASSERT_EQ(todo_done(&st, id), 0);
	ASSERT_TRUE(todo_find(&st, id)->done);
	ASSERT_EQ(todo_done(&st, 99), -ENOENT);
	ASSERT_EQ(todo_rm(&st, 99), -ENOENT);
	store_free(&st);
}

static void test_select_order_and_open_filter(void)
{
	struct store st;
	struct vec v;
	const struct todo *t;
	unsigned long late, soon, nodate;

	store_init(&st);
	add(&st, &nodate, "no date", none, NULL, mk(2026, 1, 1));
	add(&st, &late, "late", mk(2026, 3, 1), NULL, mk(2026, 1, 1));
	add(&st, &soon, "soon", mk(2026, 2, 1), NULL, mk(2026, 1, 1));
	ASSERT_EQ(todo_done(&st, late), 0);
	vec_init(&v, sizeof(t));

	ASSERT_EQ(todo_select(&st, false, &v), 0);
	ASSERT_EQ(v.len, 3);
	t = *(const struct todo **)vec_at(&v, 0);
	ASSERT_EQ(t->id, soon);
	t = *(const struct todo **)vec_at(&v, 1);
	ASSERT_EQ(t->id, late);
	t = *(const struct todo **)vec_at(&v, 2);
	ASSERT_EQ(t->id, nodate);
	vec_free(&v);

	ASSERT_EQ(todo_select(&st, true, &v), 0);
	ASSERT_EQ(v.len, 2);
	vec_free(&v);
	store_free(&st);
}

static void test_carry_moves_only_unfinished_earlier_items(void)
{
	struct store st;
	struct date today = mk(2026, 12, 23);
	unsigned long old, done, fresh, weekend;

	store_init(&st);
	add(&st, &old, "yesterday", none, NULL, mk(2026, 12, 22));
	add(&st, &done, "finished", none, NULL, mk(2026, 12, 22));
	add(&st, &weekend, "last week", none, NULL, mk(2026, 12, 18));
	add(&st, &fresh, "today", none, NULL, today);
	ASSERT_EQ(todo_done(&st, done), 0);

	ASSERT_EQ(todo_carry(&st, today), 2);
	ASSERT_EQ(date_cmp(todo_find(&st, old)->created, today), 0);
	ASSERT_EQ(date_cmp(todo_find(&st, weekend)->created, today), 0);
	ASSERT_EQ(date_cmp(todo_find(&st, done)->created, mk(2026, 12, 22)), 0);
	ASSERT_EQ(date_cmp(todo_find(&st, fresh)->created, today), 0);
	ASSERT_EQ(todo_carry(&st, today), 0); /* idempotent */
	store_free(&st);
}

static int make_and_add(struct store *st)
{
	struct todo t;
	int err = todo_new(&t, "text", none, "ISW-1", mk(2026, 1, 1));

	return err ? err : todo_add(st, &t, NULL);
}

static void test_oom_sweep_keeps_next_id_unchanged_on_failure(void)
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
		ASSERT_EQ(st.next_todo, rc == 0 ? 2 : 1);
		store_free(&st);
	}
	ASSERT_EQ(rc, 0);
}

const struct test_case todo_tests[] = {
	{ "ids_sequential", test_ids_are_sequential_and_never_reused },
	{ "new_validates", test_new_validates },
	{ "done_idempotent", test_done_is_idempotent_and_checks_id },
	{ "select_order", test_select_order_and_open_filter },
	{ "carry", test_carry_moves_only_unfinished_earlier_items },
	{ "oom_sweep", test_oom_sweep_keeps_next_id_unchanged_on_failure },
	{ NULL, NULL },
};
