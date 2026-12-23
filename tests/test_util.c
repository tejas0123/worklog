/* SPDX-License-Identifier: MIT */
#include <stdlib.h>
#include <string.h>

#include "test.h"
#include "util.h"

/* ---- allocator hook: fail exactly the Nth allocation -------------------- */

static long alloc_countdown;

static bool fail_nth(size_t size)
{
	(void)size;
	return --alloc_countdown == 0;
}

static void test_alloc_hook_fails_nth(void)
{
	char *a, *b;

	alloc_countdown = 2;
	util_set_alloc_hook(fail_nth);
	a = str_dup("one");
	b = str_dup("two");
	util_set_alloc_hook(NULL);
	ASSERT_NOT_NULL(a);
	ASSERT_NULL(b);
	free(a);
}

/* ---- vec --------------------------------------------------------------- */

static void test_vec_grows_and_keeps_order(void)
{
	struct vec v;
	int i;

	vec_init(&v, sizeof(int));
	for (i = 0; i < 1000; i++)
		ASSERT_EQ(vec_push(&v, &i), 0);
	ASSERT_EQ(v.len, 1000);
	ASSERT_TRUE(v.cap >= 1000);
	for (i = 0; i < 1000; i++)
		ASSERT_EQ(*(int *)vec_at(&v, (size_t)i), i);
	vec_free(&v);
	ASSERT_EQ(v.len, 0);
}

static void test_vec_remove_shifts_down(void)
{
	struct vec v;
	int i;

	vec_init(&v, sizeof(int));
	for (i = 0; i < 4; i++)
		ASSERT_EQ(vec_push(&v, &i), 0);
	vec_remove(&v, 1);
	ASSERT_EQ(v.len, 3);
	ASSERT_EQ(*(int *)vec_at(&v, 0), 0);
	ASSERT_EQ(*(int *)vec_at(&v, 1), 2);
	ASSERT_EQ(*(int *)vec_at(&v, 2), 3);
	vec_remove(&v, 2);
	ASSERT_EQ(v.len, 2);
	vec_free(&v);
}

static void test_vec_push_oom_leaves_vector_intact(void)
{
	struct vec v;
	int i = 7;

	vec_init(&v, sizeof(int));
	ASSERT_EQ(vec_push(&v, &i), 0);
	alloc_countdown = 1;
	util_set_alloc_hook(fail_nth);
	/* fill to capacity, then the growing push must fail cleanly */
	while (v.len < v.cap)
		ASSERT_EQ(vec_push(&v, &i), 0);
	ASSERT_EQ(vec_push(&v, &i), -ENOMEM);
	util_set_alloc_hook(NULL);
	ASSERT_EQ(v.len, v.cap);
	vec_free(&v);
}

static void test_vec_free_strs(void)
{
	struct vec v;
	char *s;

	vec_init(&v, sizeof(char *));
	s = str_dup("a");
	ASSERT_NOT_NULL(s);
	ASSERT_EQ(vec_push(&v, &s), 0);
	s = str_dup("b");
	ASSERT_NOT_NULL(s);
	ASSERT_EQ(vec_push(&v, &s), 0);
	vec_free_strs(&v); /* leak checkers verify the rest */
	ASSERT_EQ(v.len, 0);
}

/* ---- string builder ----------------------------------------------------- */

static void test_sb_append_and_detach(void)
{
	struct sb sb;
	char *s;

	sb_init(&sb);
	ASSERT_STR_EQ(sb_str(&sb), "");
	ASSERT_EQ(sb_adds(&sb, "ab"), 0);
	ASSERT_EQ(sb_addc(&sb, 'c'), 0);
	ASSERT_EQ(sb_addf(&sb, "-%d-%s", 42, "x"), 0);
	ASSERT_STR_EQ(sb_str(&sb), "abc-42-x");
	s = sb_detach(&sb);
	ASSERT_STR_EQ(s, "abc-42-x");
	ASSERT_EQ(sb.len, 0);
	free(s);
	s = sb_detach(&sb);
	ASSERT_STR_EQ(s, "");
	free(s);
}

static void test_sb_grows_past_initial_capacity(void)
{
	struct sb sb;
	int i;

	sb_init(&sb);
	for (i = 0; i < 500; i++)
		ASSERT_EQ(sb_adds(&sb, "0123456789"), 0);
	ASSERT_EQ(sb.len, 5000);
	ASSERT_EQ(strlen(sb_str(&sb)), 5000);
	sb_free(&sb);
}

static void test_sb_oom(void)
{
	struct sb sb;

	sb_init(&sb);
	alloc_countdown = 1;
	util_set_alloc_hook(fail_nth);
	ASSERT_EQ(sb_adds(&sb, "x"), -ENOMEM);
	util_set_alloc_hook(NULL);
	ASSERT_STR_EQ(sb_str(&sb), "");
	sb_free(&sb);
}

static void test_getline_handles_lf_crlf_and_last_line(void)
{
	const char *path = "tests_tmp_getline.txt";
	struct sb sb;
	FILE *fp = fopen(path, "wb");

	ASSERT_NOT_NULL(fp);
	fputs("one\r\ntwo\n\nlast", fp);
	fclose(fp);

	sb_init(&sb);
	fp = fopen(path, "rb");
	ASSERT_NOT_NULL(fp);
	ASSERT_EQ(sb_getline(&sb, fp), 1);
	ASSERT_STR_EQ(sb_str(&sb), "one");
	ASSERT_EQ(sb_getline(&sb, fp), 1);
	ASSERT_STR_EQ(sb_str(&sb), "two");
	ASSERT_EQ(sb_getline(&sb, fp), 1);
	ASSERT_STR_EQ(sb_str(&sb), "");
	ASSERT_EQ(sb_getline(&sb, fp), 1);
	ASSERT_STR_EQ(sb_str(&sb), "last");
	ASSERT_EQ(sb_getline(&sb, fp), 0);
	fclose(fp);
	sb_free(&sb);
	remove(path);
}

/* ---- escaping ---------------------------------------------------------- */

static void check_roundtrip(const char *raw, const char *escaped)
{
	struct sb sb;
	char *back = NULL;

	sb_init(&sb);
	ASSERT_EQ(sb_add_escaped(&sb, raw), 0);
	ASSERT_STR_EQ(sb_str(&sb), escaped);
	ASSERT_EQ(str_unescape(sb_str(&sb), &back), 0);
	ASSERT_STR_EQ(back, raw);
	free(back);
	sb_free(&sb);
}

static void test_escape_roundtrip(void)
{
	check_roundtrip("plain", "plain");
	check_roundtrip("", "");
	check_roundtrip("a\tb", "a\\tb");
	check_roundtrip("line1\nline2", "line1\\nline2");
	check_roundtrip("cr\rhere", "cr\\rhere");
	check_roundtrip("back\\slash", "back\\\\slash");
	check_roundtrip("\\n is not a newline", "\\\\n is not a newline");
	check_roundtrip("caf\xc3\xa9 \xe2\x9c\x93", "caf\xc3\xa9 \xe2\x9c\x93");
}

static void test_escape_output_has_no_raw_separators(void)
{
	struct sb sb;

	sb_init(&sb);
	ASSERT_EQ(sb_add_escaped(&sb, "a\tb\nc\r\n\\"), 0);
	ASSERT_TRUE(strpbrk(sb_str(&sb), "\t\n\r") == NULL);
	sb_free(&sb);
}

static void test_unescape_rejects_bad_sequences(void)
{
	char *out = NULL;

	ASSERT_EQ(str_unescape("bad\\x", &out), -EINVAL);
	ASSERT_EQ(str_unescape("trailing\\", &out), -EINVAL);
	ASSERT_NULL(out);
}

static void test_unescape_oom(void)
{
	char *out = NULL;

	alloc_countdown = 1;
	util_set_alloc_hook(fail_nth);
	ASSERT_EQ(str_unescape("x", &out), -ENOMEM);
	util_set_alloc_hook(NULL);
}

/* ---- misc helpers ------------------------------------------------------ */

static void test_str_ieq_and_icontains(void)
{
	ASSERT_TRUE(str_ieq("Done", "dONE"));
	ASSERT_TRUE(!str_ieq("Done", "Don"));
	ASSERT_TRUE(str_icontains("Fix the Login bug", "login"));
	ASSERT_TRUE(str_icontains("anything", ""));
	ASSERT_TRUE(!str_icontains("short", "longer needle"));
}

static void test_str_trim(void)
{
	char a[] = "  hi there \t\n";
	char b[] = "   ";

	ASSERT_STR_EQ(str_trim(a), "hi there");
	ASSERT_STR_EQ(str_trim(b), "");
}

static void test_str_split(void)
{
	char line[] = "a\t\tc";
	char *f[4];
	char big[] = "1\t2\t3\t4\t5";

	ASSERT_EQ(str_split(line, '\t', f, 4), 3);
	ASSERT_STR_EQ(f[0], "a");
	ASSERT_STR_EQ(f[1], "");
	ASSERT_STR_EQ(f[2], "c");
	ASSERT_EQ(str_split(big, '\t', f, 4), 5); /* max + 1: too many */
}

static void test_str_to_long(void)
{
	long v = 0;

	ASSERT_EQ(str_to_long("42", 1, 100, &v), 0);
	ASSERT_EQ(v, 42);
	ASSERT_EQ(str_to_long("-3", -5, 5, &v), 0);
	ASSERT_EQ(v, -3);
	ASSERT_EQ(str_to_long("", 1, 5, &v), -EINVAL);
	ASSERT_EQ(str_to_long("4x", 1, 5, &v), -EINVAL);
	ASSERT_EQ(str_to_long(" 4", 1, 5, &v), -EINVAL);
	ASSERT_EQ(str_to_long("6", 1, 5, &v), -ERANGE);
	ASSERT_EQ(str_to_long("99999999999999999999", 1, 5, &v), -ERANGE);
}

static void test_str_width_counts_code_points(void)
{
	ASSERT_EQ(str_width("abc"), 3);
	ASSERT_EQ(str_width("caf\xc3\xa9"), 4);
	ASSERT_EQ(str_width("\xe2\x9c\x93"), 1);
}

const struct test_case util_tests[] = {
	{ "alloc_hook_fails_nth", test_alloc_hook_fails_nth },
	{ "vec_grows_and_keeps_order", test_vec_grows_and_keeps_order },
	{ "vec_remove_shifts_down", test_vec_remove_shifts_down },
	{ "vec_push_oom", test_vec_push_oom_leaves_vector_intact },
	{ "vec_free_strs", test_vec_free_strs },
	{ "sb_append_and_detach", test_sb_append_and_detach },
	{ "sb_grows", test_sb_grows_past_initial_capacity },
	{ "sb_oom", test_sb_oom },
	{ "getline_lf_crlf", test_getline_handles_lf_crlf_and_last_line },
	{ "escape_roundtrip", test_escape_roundtrip },
	{ "escape_no_raw_separators",
	  test_escape_output_has_no_raw_separators },
	{ "unescape_rejects_bad", test_unescape_rejects_bad_sequences },
	{ "unescape_oom", test_unescape_oom },
	{ "str_ieq_icontains", test_str_ieq_and_icontains },
	{ "str_trim", test_str_trim },
	{ "str_split", test_str_split },
	{ "str_to_long", test_str_to_long },
	{ "str_width", test_str_width_counts_code_points },
	{ NULL, NULL },
};
