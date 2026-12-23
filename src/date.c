/* SPDX-License-Identifier: MIT */
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "date.h"
#include "util.h"

#define YEAR_MIN 1000
#define YEAR_MAX 9999

static const char *const month_abbr[] = {
	"jan", "feb", "mar", "apr", "may", "jun",
	"jul", "aug", "sep", "oct", "nov", "dec",
};

bool date_is_set(struct date d)
{
	return d.y != 0;
}

static bool is_leap(int y)
{
	return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

int date_days_in_month(int y, int m)
{
	static const int days[] = { 31, 28, 31, 30, 31, 30,
				    31, 31, 30, 31, 30, 31 };

	if (m < 1 || m > 12)
		return 0;
	return days[m - 1] + (m == 2 && is_leap(y));
}

bool date_valid(struct date d)
{
	return d.y >= YEAR_MIN && d.y <= YEAR_MAX && d.m >= 1 && d.m <= 12 &&
	       d.d >= 1 && d.d <= date_days_in_month(d.y, d.m);
}

/* Parse exactly @n decimal digits at @s; -1 if any is not a digit. */
static int digits(const char *s, int n)
{
	int v = 0;

	for (; n > 0; n--, s++) {
		if (!isdigit((unsigned char)*s))
			return -1;
		v = v * 10 + (*s - '0');
	}
	return v;
}

/* Parse the 10 characters of "YYYY-MM-DD" without looking past them. */
static int parse_iso_prefix(const char *s, struct date *out)
{
	struct date d;

	if (strlen(s) < 10 || s[4] != '-' || s[7] != '-')
		return -EINVAL;
	d.y = digits(s, 4);
	d.m = digits(s + 5, 2);
	d.d = digits(s + 8, 2);
	if (d.y < 0 || d.m < 0 || d.d < 0 || !date_valid(d))
		return -EINVAL;
	*out = d;
	return 0;
}

int date_parse(const char *s, struct date *out)
{
	if (strlen(s) != 10)
		return -EINVAL;
	return parse_iso_prefix(s, out);
}

int date_parse_month(const char *s, int *y, int *m)
{
	struct date d;
	char full[DATE_STR_SIZE];

	if (strlen(s) != 7 || s[4] != '-')
		return -EINVAL;
	snprintf(full, sizeof(full), "%s-01", s);
	if (date_parse(full, &d))
		return -EINVAL;
	*y = d.y;
	*m = d.m;
	return 0;
}

static int month_from_name(const char *s)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(month_abbr); i++)
		if (tolower((unsigned char)s[0]) == month_abbr[i][0] &&
		    tolower((unsigned char)s[1]) == month_abbr[i][1] &&
		    tolower((unsigned char)s[2]) == month_abbr[i][2])
			return (int)i + 1;
	return 0;
}

/* Jira's default "21/Mar/24 10:15 AM" (day/month-name/year). */
static int parse_jira_style(const char *s, struct date *out)
{
	struct date d;
	int nd = isdigit((unsigned char)s[1]) ? 2 : 1;
	int ny;

	d.d = digits(s, nd);
	if (d.d < 0 || s[nd] != '/' || strlen(s + nd + 1) < 5)
		return -EINVAL;
	d.m = month_from_name(s + nd + 1);
	if (!d.m || s[nd + 4] != '/')
		return -EINVAL;
	s += nd + 5;
	ny = isdigit((unsigned char)s[2]) && isdigit((unsigned char)s[3]) ? 4 :
									    2;
	d.y = digits(s, ny);
	if (d.y < 0 || (ny == 2 && isdigit((unsigned char)s[2])))
		return -EINVAL;
	if (ny == 2)
		d.y += 2000;
	if (!date_valid(d))
		return -EINVAL;
	*out = d;
	return 0;
}

int date_parse_loose(const char *s, struct date *out)
{
	while (isspace((unsigned char)*s))
		s++;
	if (isdigit((unsigned char)s[0]) && isdigit((unsigned char)s[1]) &&
	    isdigit((unsigned char)s[2]) && isdigit((unsigned char)s[3]))
		return parse_iso_prefix(s, out);
	if (isdigit((unsigned char)s[0]))
		return parse_jira_style(s, out);
	return -EINVAL;
}

void date_fmt(struct date d, char buf[DATE_STR_SIZE])
{
	if (!date_is_set(d))
		buf[0] = '\0';
	else
		snprintf(buf, DATE_STR_SIZE, "%04d-%02d-%02d", d.y, d.m, d.d);
}

int date_cmp(struct date a, struct date b)
{
	if (a.y != b.y)
		return a.y - b.y;
	if (a.m != b.m)
		return a.m - b.m;
	return a.d - b.d;
}

/*
 * The two conversions below are Howard Hinnant's "civil" algorithms.  They
 * shift the year to start on 1 March, which puts the leap day at the very
 * end of the year and makes the arithmetic closed-form.
 */
long date_to_days(struct date d)
{
	long y = d.y - (d.m <= 2);
	long era = (y >= 0 ? y : y - 399) / 400;
	long yoe = y - era * 400;
	long doy = (153 * (d.m + (d.m > 2 ? -3 : 9)) + 2) / 5 + d.d - 1;
	long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

	return era * 146097 + doe - 719468;
}

struct date date_from_days(long z)
{
	struct date d;
	long era, doe, yoe, y, doy, mp;

	z += 719468;
	era = (z >= 0 ? z : z - 146096) / 146097;
	doe = z - era * 146097;
	yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	y = yoe + era * 400;
	doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	mp = (5 * doy + 2) / 153;
	d.d = (int)(doy - (153 * mp + 2) / 5 + 1);
	d.m = (int)(mp < 10 ? mp + 3 : mp - 9);
	d.y = (int)(y + (d.m <= 2));
	return d;
}

struct date date_add_days(struct date d, long n)
{
	return date_from_days(date_to_days(d) + n);
}

int date_weekday(struct date d)
{
	/* 1970-01-01 was a Thursday, i.e. day 3 when Monday is 0. */
	return (int)(((date_to_days(d) + 3) % 7 + 7) % 7);
}
