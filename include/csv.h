/* SPDX-License-Identifier: MIT */
/*
 * csv.h - RFC 4180 CSV reading and writing, and ticket import/export.
 */
#ifndef WORKLOG_CSV_H
#define WORKLOG_CSV_H

#include <stdio.h>

#include "date.h"
#include "store.h"
#include "util.h"

/** What csv_import_tickets() did. */
struct csv_result {
	size_t added;
	size_t updated;
	size_t skipped;
	char first_error[160]; /* why the first row was skipped, or "" */
};

/**
 * csv_read_record - read one CSV record
 * @fp: stream opened in binary mode
 * @fields: an initialised vec of char *; receives the fields, each an
 *          owned string.  The caller frees it with vec_free_strs() after
 *          EVERY call, whatever the result.
 *
 * Handles quoted fields with embedded commas, quotes and newlines, and
 * both LF and CRLF record ends.
 *
 * Return: 1 for a record, 0 at end of input, -EBADMSG for an unterminated
 * quote, -ENOMEM, or -EIO.
 */
int csv_read_record(FILE *fp, struct vec *fields);

/**
 * csv_export_tickets - write all tickets as CSV, sorted by ID
 * @st: store (borrowed)
 * @out: destination stream
 *
 * Columns: Issue key, Summary, Epic, Status, Assignee, Reporter, Created,
 * Updated, Resolved.  Lines end in LF on every platform.
 *
 * Return: 0, -ENOMEM or -EIO.
 */
int csv_export_tickets(const struct store *st, FILE *out);

/**
 * csv_import_tickets - load tickets from a CSV file such as a Jira export
 * @st: store; tickets with an existing ID are replaced
 * @in: stream opened in binary mode
 * @today: used for dates the file does not give
 * @res: receives the counts and the first skip reason
 *
 * Columns are found by header name (case-insensitive, with the names Jira
 * uses as aliases) and unknown columns are ignored.  Statuses are mapped
 * to the nearest of the four we have.  Bad rows are skipped, not fatal.
 * On an error return the store may already contain some imported rows.
 *
 * Return: 0; -EINVAL if the header lacks a key or summary column;
 * -EBADMSG for malformed CSV; -ENOMEM; -EIO.
 */
int csv_import_tickets(struct store *st, FILE *in, struct date today,
		       struct csv_result *res);

#endif /* WORKLOG_CSV_H */
