/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <stdlib.h>

#include "store.h"
#include "test.h"

static struct date mk(int y, int m, int d)
{
	struct date x = { y, m, d };

	return x;
}

static void add(struct store *st, struct date d, const char *text)
{
	struct entry e;

	ASSERT_EQ(entry_new(&e, d, 3, NULL, text, NULL, 0), 0);
	ASSERT_EQ(entry_add(st, &e), 0);
}

static void test_new_stores_everything(void)
{
	const char *ids[] = { "isw-1", "ISW-2", "ISW-1" };
	struct entry e;

	ASSERT_EQ(entry_new(&e, mk(2026, 12, 23), 4, "Shipped it", "worked",
			    ids, 3),
		  0);
	ASSERT_EQ(e.mood, 4);
	ASSERT_TRUE(e.achievement);
	ASSERT_STR_EQ(e.note, "Shipped it");
	ASSERT_STR_EQ(e.text, "worked");
	ASSERT_EQ(e.tickets.len, 2); /* duplicate dropped */
	ASSERT_STR_EQ(*(char **)vec_at(&e.tickets, 0), "ISW-1");
	ASSERT_TRUE(entry_links(&e, "isw-2"));
	ASSERT_TRUE(!entry_links(&e, "ISW-3"));
	entry_free(&e);
}

static void test_new_without_achievement(void)
{
	struct entry e;

	ASSERT_EQ(entry_new(&e, mk(2026, 1, 1), 1, NULL, "x", NULL, 0), 0);
	ASSERT_TRUE(!e.achievement);
	ASSERT_STR_EQ(e.note, "");
	entry_free(&e);
}

static void test_new_validates(void)
{
	const char *bad[] = { "not-an-id" };
	struct entry e;
	struct date ok = mk(2026, 1, 1);

	ASSERT_EQ(entry_new(&e, mk(2026, 2, 30), 3, NULL, "x", NULL, 0),
		  -EINVAL);
	ASSERT_EQ(entry_new(&e, ok, 0, NULL, "x", NULL, 0), -EINVAL);
	ASSERT_EQ(entry_new(&e, ok, 6, NULL, "x", NULL, 0), -EINVAL);
	ASSERT_EQ(entry_new(&e, ok, 3, NULL, "", NULL, 0), -EINVAL);
	ASSERT_EQ(entry_new(&e, ok, 3, "", "x", NULL, 0), -EINVAL);
	ASSERT_EQ(entry_new(&e, ok, 3, NULL, "x", bad, 1), -EINVAL);
}

static void test_multiple_entries_per_day_and_rm(void)
{
	struct store st;

	store_init(&st);
	add(&st, mk(2026, 12, 23), "first");
	add(&st, mk(2026, 12, 23), "second");
	add(&st, mk(2026, 12, 22), "older");
	ASSERT_EQ(st.entries.len, 3);
	ASSERT_EQ(entry_rm(&st, 1), 0);
	ASSERT_EQ(st.entries.len, 2);
	ASSERT_STR_EQ(((struct entry *)vec_at(&st.entries, 1))->text, "older");
	ASSERT_EQ(entry_rm(&st, 5), -ENOENT);
	store_free(&st);
}

static void test_select_range_sorted_stable(void)
{
	struct store st;
	struct vec v;
	const struct entry *e;

	store_init(&st);
	add(&st, mk(2026, 12, 23), "b1");
	add(&st, mk(2026, 12, 21), "a");
	add(&st, mk(2026, 12, 23), "b2");
	add(&st, mk(2027, 1, 5), "outside");
	add(&st, mk(2026, 12, 20), "edge");
	vec_init(&v, sizeof(e));

	ASSERT_EQ(entry_select(&st, mk(2026, 12, 20), mk(2026, 12, 23), &v), 0);
	ASSERT_EQ(v.len, 4);
	e = *(const struct entry **)vec_at(&v, 0);
	ASSERT_STR_EQ(e->text, "edge");
	e = *(const struct entry **)vec_at(&v, 1);
	ASSERT_STR_EQ(e->text, "a");
	e = *(const struct entry **)vec_at(&v, 2);
	ASSERT_STR_EQ(e->text, "b1"); /* same day: logging order */
	e = *(const struct entry **)vec_at(&v, 3);
	ASSERT_STR_EQ(e->text, "b2");
	ASSERT_EQ(entry_index(&st, e), 2);
	vec_free(&v);
	store_free(&st);
}

static int make_and_add(struct store *st)
{
	const char *ids[] = { "ISW-1", "ISW-2" };
	struct entry e;
	int err = entry_new(&e, mk(2026, 1, 1), 3, "note", "text", ids, 2);

	return err ? err : entry_add(st, &e);
}

static void test_oom_sweep(void)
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
		store_free(&st);
	}
	ASSERT_EQ(rc, 0);
}

const struct test_case entry_tests[] = {
	{ "new_stores_everything", test_new_stores_everything },
	{ "new_without_achievement", test_new_without_achievement },
	{ "new_validates", test_new_validates },
	{ "many_per_day_and_rm", test_multiple_entries_per_day_and_rm },
	{ "select_sorted_stable", test_select_range_sorted_stable },
	{ "oom_sweep", test_oom_sweep },
	{ NULL, NULL },
};
