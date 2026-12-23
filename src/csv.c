/* SPDX-License-Identifier: MIT */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "csv.h"

/* ---- reading ------------------------------------------------------------ */

/* Move the finished field into the vector (which then owns it). */
static int push_field(struct vec *fields, struct sb *field)
{
	char *s = sb_detach(field);
	int err;

	if (!s)
		return -ENOMEM;
	err = vec_push(fields, &s);
	if (err)
		free(s);
	return err;
}

/* After an opening quote: copy up to the closing one ("" is a literal "). */
static int read_quoted(FILE *fp, struct sb *field)
{
	int c, err;

	for (;;) {
		c = getc(fp);
		if (c == EOF)
			return ferror(fp) ? -EIO : -EBADMSG;
		if (c == '"') {
			c = getc(fp);
			if (c != '"') {
				if (c != EOF)
					ungetc(c, fp);
				return 0;
			}
		}
		err = sb_addc(field, (char)c);
		if (err)
			return err;
	}
}

int csv_read_record(FILE *fp, struct vec *fields)
{
	struct sb field;
	bool any = false;
	int c, err = 0;

	sb_init(&field);
	while (!err && (c = getc(fp)) != EOF && c != '\n') {
		any = true;
		if (c == '"' && field.len == 0)
			err = read_quoted(fp, &field);
		else if (c == ',')
			err = push_field(fields, &field);
		else if (c != '\r')
			err = sb_addc(&field, (char)c);
	}
	if (!err && ferror(fp))
		err = -EIO;
	if (!err && !any && c == EOF)
		goto out_free; /* clean end of input */
	if (!err)
		err = push_field(fields, &field);
	if (!err)
		err = 1;
out_free:
	sb_free(&field);
	return err;
}

/* ---- writing ------------------------------------------------------------ */

static int put_field(FILE *out, const char *s)
{
	bool quote = strpbrk(s, ",\"\r\n") != NULL || *s == ' ';

	if (!quote)
		return fputs(s, out) == EOF ? -EIO : 0;
	if (fputc('"', out) == EOF)
		return -EIO;
	for (; *s; s++)
		if ((*s == '"' && fputc('"', out) == EOF) ||
		    fputc(*s, out) == EOF)
			return -EIO;
	return fputc('"', out) == EOF ? -EIO : 0;
}

static int put_row(FILE *out, const char *const *f, size_t n)
{
	size_t i;
	int err = 0;

	for (i = 0; i < n && !err; i++) {
		if (i && fputc(',', out) == EOF)
			return -EIO;
		err = put_field(out, f[i]);
	}
	return err ? err : fputc('\n', out) == EOF ? -EIO : 0;
}

static int export_one(FILE *out, const struct ticket *t)
{
	char c[DATE_STR_SIZE], u[DATE_STR_SIZE], r[DATE_STR_SIZE];
	const char *f[] = { t->id,
			    t->summary,
			    t->epic,
			    status_name(t->status),
			    t->assignee,
			    t->reporter,
			    c,
			    u,
			    r };

	date_fmt(t->created, c);
	date_fmt(t->updated, u);
	date_fmt(t->resolved, r);
	return put_row(out, f, ARRAY_SIZE(f));
}

int csv_export_tickets(const struct store *st, FILE *out)
{
	static const char *const header[] = {
		"Issue key", "Summary", "Epic",	   "Status",  "Assignee",
		"Reporter",  "Created", "Updated", "Resolved"
	};
	struct ticket_filter all = { .status = -1 };
	struct vec sel;
	size_t i;
	int err;

	vec_init(&sel, sizeof(struct ticket *));
	err = ticket_select(st, &all, &sel);
	if (!err)
		err = put_row(out, header, ARRAY_SIZE(header));
	for (i = 0; i < sel.len && !err; i++)
		err = export_one(out, *(struct ticket **)vec_at(&sel, i));
	vec_free(&sel);
	return err;
}

/* ---- importing ---------------------------------------------------------- */

enum col {
	COL_KEY,
	COL_SUMMARY,
	COL_EPIC,
	COL_STATUS,
	COL_ASSIGNEE,
	COL_REPORTER,
	COL_CREATED,
	COL_UPDATED,
	COL_RESOLVED,
	COL_COUNT,
};

/* Header names per column, best match first.  Jira's exports vary with
 * the instance's configuration, hence the generous alias lists. */
static const char *const aliases[COL_COUNT][8] = {
	[COL_KEY] = { "issue key", "key", "ticket", "ticket id" },
	[COL_SUMMARY] = { "summary", "title" },
	[COL_EPIC] = { "epic name", "custom field (epic name)", "epic link",
		       "custom field (epic link)", "epic", "parent summary" },
	[COL_STATUS] = { "status" },
	[COL_ASSIGNEE] = { "assignee" },
	[COL_REPORTER] = { "reporter" },
	[COL_CREATED] = { "created" },
	[COL_UPDATED] = { "updated" },
	[COL_RESOLVED] = { "resolved", "resolution date" },
};

/* Column positions found in the header, -1 where absent. */
struct colmap {
	int idx[COL_COUNT];
};

static int find_column(const struct vec *hdr, const char *const *names)
{
	size_t i, j;

	for (j = 0; j < 8 && names[j]; j++)
		for (i = 0; i < hdr->len; i++)
			if (str_ieq(str_trim(*(char **)vec_at(hdr, i)),
				    names[j]))
				return (int)i;
	return -1;
}

static int map_header(struct vec *hdr, struct colmap *m)
{
	char *first;
	int c;

	/* Excel writes a byte order mark in front of the first column. */
	if (hdr->len) {
		first = *(char **)vec_at(hdr, 0);
		if (strncmp(first, "\xEF\xBB\xBF", 3) == 0)
			memmove(first, first + 3, strlen(first) - 2);
	}
	for (c = 0; c < COL_COUNT; c++)
		m->idx[c] = find_column(hdr, aliases[c]);
	return m->idx[COL_KEY] < 0 || m->idx[COL_SUMMARY] < 0 ? -EINVAL : 0;
}

/* The field in column @c of @row, or "" if the column is absent/short. */
static const char *cell(const struct vec *row, const struct colmap *m,
			enum col c)
{
	int i = m->idx[c];

	if (i < 0 || (size_t)i >= row->len)
		return "";
	return str_trim(*(char **)vec_at(row, (size_t)i));
}

/* Make a foreign value fit a ticket field: no control characters (a
 * Jira summary can contain newlines) and at most TICKET_FIELD_MAX bytes,
 * cut on a UTF-8 boundary. */
static void tidy(char *s)
{
	size_t n = strlen(s);
	char *p;

	for (p = s; *p; p++)
		if ((unsigned char)*p < 0x20)
			*p = ' ';
	if (n <= TICKET_FIELD_MAX)
		return;
	n = TICKET_FIELD_MAX;
	while (n && ((unsigned char)s[n] & 0xC0) == 0x80)
		n--;
	s[n] = '\0';
}

static struct date cell_date(const struct vec *row, const struct colmap *m,
			     enum col c, struct date fallback)
{
	struct date d;

	return date_parse_loose(cell(row, m, c), &d) ? fallback : d;
}

static void skip(struct csv_result *res, size_t row, const char *why,
		 const char *what)
{
	if (!res->skipped++)
		snprintf(res->first_error, sizeof(res->first_error),
			 "row %zu: %s '%.60s'", row, why, what);
}

/* Turn one CSV row into a ticket and store it. */
static int import_row(struct store *st, struct vec *row, const struct colmap *m,
		      struct date today, size_t rownum, struct csv_result *res)
{
	char *fields[COL_COUNT];
	struct ticket t;
	enum status status;
	struct date created, updated;
	bool replaced;
	int c, err;

	for (c = 0; c < COL_COUNT; c++) {
		fields[c] = str_dup(cell(row, m, (enum col)c));
		if (!fields[c]) {
			while (c--)
				free(fields[c]);
			return -ENOMEM;
		}
		tidy(fields[c]);
	}
	status = status_from_text(fields[COL_STATUS]);
	created = cell_date(row, m, COL_CREATED, today);
	updated = cell_date(row, m, COL_UPDATED, created);
	err = ticket_new(&t, fields[COL_KEY], fields[COL_SUMMARY],
			 fields[COL_EPIC], fields[COL_ASSIGNEE],
			 fields[COL_REPORTER], status, created);
	if (err == -EINVAL) {
		skip(res, rownum, "invalid ticket", fields[COL_KEY]);
		err = 0;
	} else if (!err) {
		t.updated = updated;
		memset(&t.resolved, 0, sizeof(t.resolved));
		if (status_is_closed(status))
			t.resolved = cell_date(row, m, COL_RESOLVED, updated);
		err = ticket_put(st, &t, &replaced);
		if (!err)
			*(replaced ? &res->updated : &res->added) += 1;
	}
	for (c = 0; c < COL_COUNT; c++)
		free(fields[c]);
	return err;
}

/* A line with no content at all (Excel pads files with them). */
static bool row_is_blank(const struct vec *row)
{
	return row->len == 1 && **(char **)vec_at(row, 0) == '\0';
}

static int import_rows(struct store *st, FILE *in, const struct colmap *m,
		       struct date today, struct csv_result *res)
{
	struct vec row;
	size_t rownum = 1;
	int rc, err;

	for (;;) {
		vec_init(&row, sizeof(char *));
		rc = csv_read_record(in, &row);
		rownum++;
		if (rc > 0 && !row_is_blank(&row)) {
			err = import_row(st, &row, m, today, rownum, res);
			rc = err ? err : 1;
		}
		vec_free_strs(&row);
		if (rc <= 0)
			return rc;
	}
}

int csv_import_tickets(struct store *st, FILE *in, struct date today,
		       struct csv_result *res)
{
	struct colmap map;
	struct vec hdr;
	int rc;

	memset(res, 0, sizeof(*res));
	vec_init(&hdr, sizeof(char *));
	rc = csv_read_record(in, &hdr);
	if (rc == 0)
		rc = -EINVAL; /* empty file: no header at all */
	if (rc > 0)
		rc = map_header(&hdr, &map);
	vec_free_strs(&hdr);
	if (rc < 0)
		return rc;
	return import_rows(st, in, &map, today, res);
}
