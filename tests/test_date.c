/* SPDX-License-Identifier: MIT */
#include <errno.h>

#include "date.h"
#include "util.h"
#include "test.h"

static struct date mk(int y, int m, int d)
{
	struct date x = { y, m, d };

	return x;
}

static void test_parse_accepts_valid_dates(void)
{
	struct date d;

	ASSERT_EQ(date_parse("2026-12-23", &d), 0);
	ASSERT_EQ(d.y, 2026);
	ASSERT_EQ(d.m, 12);
	ASSERT_EQ(d.d, 23);
}

static void test_parse_leap_years(void)
{
	struct date d;

	ASSERT_EQ(date_parse("2024-02-29", &d), 0);
	ASSERT_EQ(date_parse("2000-02-29", &d), 0);
	ASSERT_EQ(date_parse("2023-02-29", &d), -EINVAL);
	ASSERT_EQ(date_parse("1900-02-29", &d), -EINVAL);
}

static void test_parse_rejects_malformed(void)
{
	static const char *const bad[] = {
		"",
		"2026-1-5",
		"26-01-05",
		"2026/01/05",
		"2026-13-01",
		"2026-00-10",
		"2026-04-31",
		"2026-01-00",
		"2026-01-051",
		" 2026-01-05",
		"abcd-ef-gh",
		"2026-01-0x",
	};
	struct date d = { 7, 7, 7 };
	size_t i;

	for (i = 0; i < ARRAY_SIZE(bad); i++) {
		ASSERT_EQ(date_parse(bad[i], &d), -EINVAL);
		ASSERT_EQ(d.y, 7); /* untouched on error */
	}
}

static void test_parse_month(void)
{
	int y = 0, m = 0;

	ASSERT_EQ(date_parse_month("2026-03", &y, &m), 0);
	ASSERT_EQ(y, 2026);
	ASSERT_EQ(m, 3);
	ASSERT_EQ(date_parse_month("2026-13", &y, &m), -EINVAL);
	ASSERT_EQ(date_parse_month("2026-3", &y, &m), -EINVAL);
	ASSERT_EQ(date_parse_month("2026-03-01", &y, &m), -EINVAL);
}

static void test_parse_loose_jira_formats(void)
{
	struct date d;

	ASSERT_EQ(date_parse_loose("2024-03-21 10:15", &d), 0);
	ASSERT_EQ(d.d, 21);
	ASSERT_EQ(date_parse_loose("2024-03-21T10:15:00.000+0000", &d), 0);
	ASSERT_EQ(d.m, 3);
	ASSERT_EQ(date_parse_loose("21/Mar/24 10:15 AM", &d), 0);
	ASSERT_EQ(d.y, 2024);
	ASSERT_EQ(d.m, 3);
	ASSERT_EQ(d.d, 21);
	ASSERT_EQ(date_parse_loose("1/dec/2025", &d), 0);
	ASSERT_EQ(d.y, 2025);
	ASSERT_EQ(d.m, 12);
	ASSERT_EQ(d.d, 1);
	ASSERT_EQ(date_parse_loose("  2024-03-21", &d), 0);
}

static void test_parse_loose_rejects_junk(void)
{
	struct date d;

	ASSERT_EQ(date_parse_loose("", &d), -EINVAL);
	ASSERT_EQ(date_parse_loose("yesterday", &d), -EINVAL);
	ASSERT_EQ(date_parse_loose("31/Feb/24", &d), -EINVAL);
	ASSERT_EQ(date_parse_loose("21/Xyz/24", &d), -EINVAL);
	ASSERT_EQ(date_parse_loose("2024-02-30", &d), -EINVAL);
	ASSERT_EQ(date_parse_loose("21/Mar/", &d), -EINVAL);
}

static void test_format(void)
{
	char buf[DATE_STR_SIZE];

	date_fmt(mk(2026, 1, 5), buf);
	ASSERT_STR_EQ(buf, "2026-01-05");
	date_fmt(mk(0, 0, 0), buf);
	ASSERT_STR_EQ(buf, "");
}

static void test_compare(void)
{
	ASSERT_TRUE(date_cmp(mk(2026, 1, 5), mk(2026, 1, 5)) == 0);
	ASSERT_TRUE(date_cmp(mk(2026, 1, 5), mk(2026, 1, 6)) < 0);
	ASSERT_TRUE(date_cmp(mk(2026, 2, 1), mk(2026, 1, 31)) > 0);
	ASSERT_TRUE(date_cmp(mk(2025, 12, 31), mk(2026, 1, 1)) < 0);
}

static void test_days_epoch_and_roundtrip(void)
{
	struct date d;
	long n;

	ASSERT_EQ(date_to_days(mk(1970, 1, 1)), 0);
	ASSERT_EQ(date_to_days(mk(1970, 1, 2)), 1);
	ASSERT_EQ(date_to_days(mk(1969, 12, 31)), -1);
	ASSERT_EQ(date_to_days(mk(2000, 3, 1)), 11017);
	for (n = -800000; n < 2000000; n += 997) {
		d = date_from_days(n);
		ASSERT_TRUE(date_valid(d) || d.y < 1000 || d.y > 9999);
		ASSERT_EQ(date_to_days(d), n);
	}
}

static void test_add_days_crosses_boundaries(void)
{
	struct date d = date_add_days(mk(2024, 2, 28), 2);

	ASSERT_EQ(d.m, 3);
	ASSERT_EQ(d.d, 1);
	d = date_add_days(mk(2026, 1, 1), -1);
	ASSERT_EQ(d.y, 2025);
	ASSERT_EQ(d.m, 12);
	ASSERT_EQ(d.d, 31);
	d = date_add_days(mk(2026, 12, 23), 365);
	ASSERT_EQ(d.y, 2027);
	ASSERT_EQ(d.m, 12);
	ASSERT_EQ(d.d, 23);
}

static void test_weekday(void)
{
	ASSERT_EQ(date_weekday(mk(1970, 1, 1)), 3);   /* Thursday */
	ASSERT_EQ(date_weekday(mk(2026, 12, 23)), 2); /* Wednesday */
	ASSERT_EQ(date_weekday(mk(2024, 2, 29)), 3);
	ASSERT_EQ(date_weekday(mk(1969, 12, 28)), 6); /* Sunday */
}

static void test_days_in_month(void)
{
	ASSERT_EQ(date_days_in_month(2026, 2), 28);
	ASSERT_EQ(date_days_in_month(2024, 2), 29);
	ASSERT_EQ(date_days_in_month(2026, 12), 31);
	ASSERT_EQ(date_days_in_month(2026, 13), 0);
}

const struct test_case date_tests[] = {
	{ "parse_valid", test_parse_accepts_valid_dates },
	{ "parse_leap_years", test_parse_leap_years },
	{ "parse_malformed", test_parse_rejects_malformed },
	{ "parse_month", test_parse_month },
	{ "parse_loose_jira", test_parse_loose_jira_formats },
	{ "parse_loose_junk", test_parse_loose_rejects_junk },
	{ "format", test_format },
	{ "compare", test_compare },
	{ "days_roundtrip", test_days_epoch_and_roundtrip },
	{ "add_days", test_add_days_crosses_boundaries },
	{ "weekday", test_weekday },
	{ "days_in_month", test_days_in_month },
	{ NULL, NULL },
};
