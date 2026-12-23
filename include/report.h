/* SPDX-License-Identifier: MIT */
/*
 * report.h - everything that prints: tables, day views, the summary and
 * the Markdown "brag" document.
 *
 * Reports only read the store.  They write to a struct out so that colour
 * is a property of the destination, decided once by the caller.
 */
#ifndef WORKLOG_REPORT_H
#define WORKLOG_REPORT_H

#include <stdbool.h>
#include <stdio.h>

#include "store.h"
#include "util.h"

struct out {
	FILE *fp;
	bool color; /* emit ANSI escapes */
};

/** Tickets per epic, as computed by summary_compute(). */
struct epic_count {
	char *name; /* owned; "(no epic)" for tickets without one */
	size_t n;
};

/** Tickets resolved (Done) in one month. */
struct month_count {
	int y;
	int m;
	size_t n;
};

/** Numbers shown by "worklog summary". */
struct summary {
	size_t tickets;
	size_t by_status[ST_COUNT];
	struct vec epics;  /* struct epic_count, biggest first */
	struct vec months; /* struct month_count, oldest first */
	size_t entries;
	size_t days_logged; /* distinct dates with at least one entry */
	size_t achievements;
	size_t streak; /* consecutive logged days ending today or yesterday */
	size_t open_todos;
};

/**
 * summary_compute - gather the statistics
 * @st: store (borrowed)
 * @today: reference day for the streak
 * @s: receives the result; release with summary_free() on success only
 *
 * The streak counts back from today, or from yesterday when today has no
 * entry yet, so it does not read 0 every morning before you log.
 *
 * Return: 0 or -ENOMEM.
 */
int summary_compute(const struct store *st, struct date today,
		    struct summary *s);

/** summary_free - release what summary_compute() allocated. */
void summary_free(struct summary *s);

/**
 * report_summary - print the statistics
 * @o: destination (borrowed)
 * @st: store (borrowed)
 * @today: reference day
 *
 * Return: 0, -ENOMEM or -EIO.
 */
int report_summary(const struct out *o, const struct store *st,
		   struct date today);

/**
 * report_tickets - print a table of tickets
 * @o: destination
 * @sel: vec of "const struct ticket *" (borrowed, e.g. from ticket_select())
 *
 * Return: 0, -ENOMEM or -EIO.
 */
int report_tickets(const struct out *o, const struct vec *sel);

/** report_ticket - print every field of one ticket.  Return: 0 or -EIO. */
int report_ticket(const struct out *o, const struct ticket *t);

/**
 * report_todos - print a table of TODOs
 * @o: destination
 * @sel: vec of "const struct todo *" (borrowed, e.g. from todo_select())
 * @today: open items due before this day are shown as overdue
 *
 * Return: 0, -ENOMEM or -EIO.
 */
int report_todos(const struct out *o, const struct vec *sel, struct date today);

/**
 * report_day - print one day: its log entries and the TODOs created or
 * due that day
 * @o: destination
 * @st: store (borrowed)
 * @day: the date
 *
 * Return: 0, -ENOMEM or -EIO.
 */
int report_day(const struct out *o, const struct store *st, struct date day);

/**
 * report_range - print every day in [@from, @to] that has something
 * @o: destination
 * @st: store (borrowed)
 * @from: first day
 * @to: last day
 *
 * Return: 0, -ENOMEM or -EIO.
 */
int report_range(const struct out *o, const struct store *st, struct date from,
		 struct date to);

/**
 * report_brag - write the Markdown brag document
 * @st: store (borrowed)
 * @fp: destination, opened in binary mode so the output has LF endings
 * @today: stamped into the header (a parameter keeps the output testable)
 *
 * Done tickets and achievements, grouped by epic and then by month.  An
 * achievement belongs to the epic of the first ticket it links that exists.
 *
 * Return: 0, -ENOMEM or -EIO.
 */
int report_brag(const struct store *st, FILE *fp, struct date today);

#endif /* WORKLOG_REPORT_H */
