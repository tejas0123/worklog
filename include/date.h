/* SPDX-License-Identifier: MIT */
/*
 * date.h - calendar dates without time zones.
 *
 * Everything here is pure arithmetic on the proleptic Gregorian calendar,
 * so results never depend on the C library's locale or time zone.  The
 * only clock access is platform_today() in platform.h.
 */
#ifndef WORKLOG_DATE_H
#define WORKLOG_DATE_H

#include <stdbool.h>

/* "YYYY-MM-DD" plus the terminating NUL. */
#define DATE_STR_SIZE 11

/* A zero year means "no date"; use date_is_set() instead of comparing. */
struct date {
	int y;
	int m;
	int d;
};

/** date_is_set - true if @d holds a date (as opposed to "none"). */
bool date_is_set(struct date d);

/** date_valid - true if @d is a real calendar date in years 1000..9999. */
bool date_valid(struct date d);

/** date_days_in_month - days in month @m (1..12) of year @y, 0 if bad @m. */
int date_days_in_month(int y, int m);

/**
 * date_parse - parse strictly formatted "YYYY-MM-DD"
 * @s: text (borrowed)
 * @out: receives the date; untouched on error
 *
 * Return: 0, or -EINVAL if the text is malformed or not a real date
 * (so 2023-02-29 is rejected but 2024-02-29 is accepted).
 */
int date_parse(const char *s, struct date *out);

/**
 * date_parse_loose - parse the date formats found in Jira exports
 * @s: text (borrowed): "2024-03-21", "2024-03-21 10:15",
 *     "2024-03-21T10:15:00.000+0000", "21/Mar/24 10:15 AM", "21/Mar/2024"
 * @out: receives the date; untouched on error
 *
 * Any trailing time of day is ignored.
 *
 * Return: 0 or -EINVAL.
 */
int date_parse_loose(const char *s, struct date *out);

/**
 * date_parse_month - parse "YYYY-MM"
 * @s: text (borrowed)
 * @y: receives the year
 * @m: receives the month, 1..12
 *
 * Return: 0 or -EINVAL.
 */
int date_parse_month(const char *s, int *y, int *m);

/** date_fmt - write "YYYY-MM-DD" (or "" if unset) into @buf. */
void date_fmt(struct date d, char buf[DATE_STR_SIZE]);

/** date_cmp - negative, zero or positive as @a is before, equal, after @b. */
int date_cmp(struct date a, struct date b);

/** date_to_days - days since 1970-01-01 (negative before it). */
long date_to_days(struct date d);

/** date_from_days - inverse of date_to_days(). */
struct date date_from_days(long days);

/** date_add_days - @d shifted by @n days (may be negative). */
struct date date_add_days(struct date d, long n);

/** date_weekday - 0 for Monday through 6 for Sunday. */
int date_weekday(struct date d);

#endif /* WORKLOG_DATE_H */
