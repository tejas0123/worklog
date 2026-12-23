/* SPDX-License-Identifier: MIT */
/*
 * store.c - the in-memory database and its text file format.
 *
 * The format is specified in docs/FORMAT.md.  In short: a "#worklog v1"
 * header, then one record per line, fields separated by tabs and escaped
 * so that a field can never contain a raw tab or newline.
 */
#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "store.h"

#define FORMAT_MAGIC   "#worklog v"
#define FORMAT_VERSION 1
#define MAX_FIELDS     12
#define COPY_CHUNK     4096

void store_init(struct store *st)
{
	memset(st, 0, sizeof(*st));
	vec_init(&st->tickets, sizeof(struct ticket));
	vec_init(&st->entries, sizeof(struct entry));
	vec_init(&st->todos, sizeof(struct todo));
	st->next_todo = 1;
}

void store_clear(struct store *st)
{
	size_t i;

	for (i = 0; i < st->tickets.len; i++)
		ticket_free(vec_at(&st->tickets, i));
	for (i = 0; i < st->entries.len; i++)
		entry_free(vec_at(&st->entries, i));
	for (i = 0; i < st->todos.len; i++)
		todo_free(vec_at(&st->todos, i));
	vec_free(&st->tickets);
	vec_free(&st->entries);
	vec_free(&st->todos);
	st->next_todo = 1;
}

void store_free(struct store *st)
{
	store_clear(st);
	free(st->path);
	st->path = NULL;
}

/* ---- loading ------------------------------------------------------------ */

/* Record why a line is bad and return the error code for it. */
static int bad(struct store *st, const char *fmt, ...) PRINTF_LIKE(2, 3);

static int bad(struct store *st, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(st->errmsg, sizeof(st->errmsg), fmt, ap);
	va_end(ap);
	return -EBADMSG;
}

/* A date field: empty means "none" when @required is false. */
static int field_date(struct store *st, const char *s, bool required,
		      struct date *out)
{
	memset(out, 0, sizeof(*out));
	if (!*s)
		return required ? bad(st, "missing date") : 0;
	if (date_parse(s, out))
		return bad(st, "invalid date '%s'", s);
	return 0;
}

static int field_flag(struct store *st, const char *s, bool *out)
{
	if (strcmp(s, "0") && strcmp(s, "1"))
		return bad(st, "flag must be 0 or 1, not '%s'", s);
	*out = s[0] == '1';
	return 0;
}

static int load_ticket(struct store *st, char **f, size_t n)
{
	struct date created = { 0, 0, 0 }, updated = { 0, 0, 0 };
	struct date resolved = { 0, 0, 0 };
	struct ticket t;
	enum status status;
	int err;

	/* T id summary epic status assignee reporter created updated resolved */
	if (n != 10)
		return bad(st, "ticket needs 10 fields, found %zu", n);
	if (status_parse(f[4], &status))
		return bad(st, "unknown status '%s'", f[4]);
	err = field_date(st, f[7], true, &created);
	if (!err)
		err = field_date(st, f[8], true, &updated);
	if (!err)
		err = field_date(st, f[9], false, &resolved);
	if (err)
		return err;
	err = ticket_new(&t, f[1], f[2], f[3], f[5], f[6], status, created);
	if (err == -EINVAL)
		return bad(st, "invalid ticket '%s'", f[1]);
	if (err)
		return err;
	t.updated = updated;
	t.resolved = resolved;
	err = ticket_add(st, &t);
	return err == -EEXIST ? bad(st, "duplicate ticket '%s'", f[1]) : err;
}

/* Split the comma-separated ID list into a borrowed-pointer vector. */
static int split_ids(char *s, struct vec *ids)
{
	int err;

	while (*s) {
		char *comma = strchr(s, ',');

		if (comma)
			*comma = '\0';
		err = vec_push(ids, &s);
		if (err)
			return err;
		if (!comma)
			break;
		s = comma + 1;
	}
	return 0;
}

static int load_entry(struct store *st, char **f, size_t n)
{
	struct date date;
	struct entry e;
	struct vec ids;
	bool flag = false;
	long mood = 0;
	int err;

	/* L date mood achievement note text tickets */
	if (n != 7)
		return bad(st, "log entry needs 7 fields, found %zu", n);
	err = field_date(st, f[1], true, &date);
	if (!err && str_to_long(f[2], MOOD_MIN, MOOD_MAX, &mood))
		err = bad(st, "mood must be %d-%d", MOOD_MIN, MOOD_MAX);
	if (!err)
		err = field_flag(st, f[3], &flag);
	if (err)
		return err;
	vec_init(&ids, sizeof(char *));
	err = split_ids(f[6], &ids);
	if (!err)
		err = entry_new(&e, date, (int)mood, flag ? f[4] : NULL, f[5],
				ids.data, ids.len);
	vec_free(&ids);
	if (err == -EINVAL)
		return bad(st, "invalid log entry");
	return err ? err : entry_add(st, &e);
}

static int load_todo(struct store *st, char **f, size_t n)
{
	struct date created = { 0, 0, 0 }, due = { 0, 0, 0 };
	struct todo t;
	bool done = false;
	long id;
	int err;

	/* D id done created due ticket text */
	if (n != 7)
		return bad(st, "todo needs 7 fields, found %zu", n);
	if (str_to_long(f[1], 1, 1L << 30, &id))
		return bad(st, "invalid todo id '%s'", f[1]);
	err = field_flag(st, f[2], &done);
	if (!err)
		err = field_date(st, f[3], true, &created);
	if (!err)
		err = field_date(st, f[4], false, &due);
	if (err)
		return err;
	if (todo_find(st, (unsigned long)id))
		return bad(st, "duplicate todo id %ld", id);
	err = todo_new(&t, f[6], due, f[5], created);
	if (err == -EINVAL)
		return bad(st, "invalid todo %ld", id);
	if (err)
		return err;
	t.id = (unsigned long)id;
	t.done = done;
	err = vec_push(&st->todos, &t);
	if (err)
		todo_free(&t);
	else if (t.id >= st->next_todo)
		st->next_todo = t.id + 1;
	return err;
}

/* Meta records carry settings; keys we do not know are skipped, which
 * lets a newer minor version add keys without breaking older readers. */
static int load_meta(struct store *st, char **f, size_t n, unsigned long *next)
{
	long v;

	if (n < 3)
		return bad(st, "meta record needs a key and a value");
	if (strcmp(f[1], "next_todo") == 0) {
		if (str_to_long(f[2], 1, 1L << 30, &v))
			return bad(st, "invalid next_todo '%s'", f[2]);
		*next = (unsigned long)v;
	}
	return 0;
}

static int load_record(struct store *st, char *line, unsigned long *next)
{
	char *f[MAX_FIELDS];
	size_t n = str_split(line, '\t', f, MAX_FIELDS), i;

	if (n > MAX_FIELDS)
		return bad(st, "too many fields");
	for (i = 1; i < n; i++)
		if (str_unescape_inplace(f[i]))
			return bad(st, "bad escape sequence in field %zu",
				   i + 1);
	if (strcmp(f[0], "T") == 0)
		return load_ticket(st, f, n);
	if (strcmp(f[0], "L") == 0)
		return load_entry(st, f, n);
	if (strcmp(f[0], "D") == 0)
		return load_todo(st, f, n);
	if (strcmp(f[0], "M") == 0)
		return load_meta(st, f, n, next);
	return bad(st, "unknown record type '%.8s'", f[0]);
}

/* Accept "#worklog v1"; explain anything else. */
static int check_header(struct store *st, const char *line)
{
	long ver;

	if (strncmp(line, "\xEF\xBB\xBF", 3) == 0) /* editors add a BOM */
		line += 3;
	if (strncmp(line, FORMAT_MAGIC, strlen(FORMAT_MAGIC)) != 0)
		return bad(st,
			   "not a worklog file (missing '#worklog' header)");
	if (str_to_long(line + strlen(FORMAT_MAGIC), 1, 1000000, &ver))
		return bad(st, "unreadable format version");
	if (ver > FORMAT_VERSION)
		return bad(st,
			   "written by a newer worklog (format v%ld, this "
			   "build reads v%d)",
			   ver, FORMAT_VERSION);
	return 0;
}

static int load_lines(struct store *st, FILE *fp, size_t *lineno)
{
	unsigned long next = 0;
	struct sb sb;
	int rc;

	sb_init(&sb);
	rc = sb_getline(&sb, fp);
	if (rc == 0)
		rc = bad(st, "file is empty");
	else if (rc > 0)
		rc = check_header(st, sb_str(&sb));
	*lineno = 1;
	while (rc >= 0 && (rc = sb_getline(&sb, fp)) > 0) {
		const char *s = sb_str(&sb);

		(*lineno)++;
		if (*s == '\0' || *s == '#')
			continue;
		rc = load_record(st, sb.buf, &next);
		if (rc)
			break;
	}
	sb_free(&sb);
	if (rc < 0)
		return rc == -EFBIG ? bad(st, "line too long") : rc;
	if (next > st->next_todo)
		st->next_todo = next;
	return 0;
}

int store_load(struct store *st, const char *path)
{
	size_t lineno = 0;
	char why[sizeof(st->errmsg)];
	FILE *fp;
	int err;

	store_clear(st);
	free(st->path);
	st->errmsg[0] = '\0';
	st->path = str_dup(path);
	if (!st->path)
		return -ENOMEM;
	fp = platform_fopen(path, "rb");
	if (!fp)
		return errno == ENOENT ? -ENOENT : errno ? -errno : -EIO;
	err = load_lines(st, fp, &lineno);
	fclose(fp);
	if (err == -EBADMSG) {
		memcpy(why, st->errmsg, sizeof(why));
		snprintf(st->errmsg, sizeof(st->errmsg), "line %zu: %.120s",
			 lineno, why);
	}
	if (err)
		store_clear(st);
	return err;
}

/* ---- saving ------------------------------------------------------------- */

/* Write one record: escaped fields joined by tabs, ended by a bare LF. */
static int emit(FILE *fp, struct sb *sb, const char *const *f, size_t n)
{
	size_t i;
	int err = 0;

	sb_reset(sb);
	for (i = 0; i < n && !err; i++) {
		if (i)
			err = sb_addc(sb, '\t');
		if (!err)
			err = sb_add_escaped(sb, f[i]);
	}
	if (!err)
		err = sb_addc(sb, '\n');
	if (err)
		return err;
	return fwrite(sb->buf, 1, sb->len, fp) == sb->len ? 0 : -EIO;
}

static int save_ticket(FILE *fp, struct sb *sb, const struct ticket *t)
{
	char c[DATE_STR_SIZE], u[DATE_STR_SIZE], r[DATE_STR_SIZE];
	const char *f[] = { "T",
			    t->id,
			    t->summary,
			    t->epic,
			    status_token(t->status),
			    t->assignee,
			    t->reporter,
			    c,
			    u,
			    r };

	date_fmt(t->created, c);
	date_fmt(t->updated, u);
	date_fmt(t->resolved, r);
	return emit(fp, sb, f, ARRAY_SIZE(f));
}

static int join_ids(const struct vec *ids, struct sb *out)
{
	size_t i;
	int err = 0;

	for (i = 0; i < ids->len && !err; i++) {
		if (i)
			err = sb_addc(out, ',');
		if (!err)
			err = sb_adds(out, *(char **)vec_at(ids, i));
	}
	return err;
}

static int save_entry(FILE *fp, struct sb *sb, const struct entry *e)
{
	char d[DATE_STR_SIZE], mood[4];
	struct sb ids;
	const char *f[7];
	int err;

	sb_init(&ids);
	err = join_ids(&e->tickets, &ids);
	if (!err) {
		date_fmt(e->date, d);
		snprintf(mood, sizeof(mood), "%d", e->mood);
		f[0] = "L";
		f[1] = d;
		f[2] = mood;
		f[3] = e->achievement ? "1" : "0";
		f[4] = e->note;
		f[5] = e->text;
		f[6] = sb_str(&ids);
		err = emit(fp, sb, f, ARRAY_SIZE(f));
	}
	sb_free(&ids);
	return err;
}

static int save_todo(FILE *fp, struct sb *sb, const struct todo *t)
{
	char id[24], c[DATE_STR_SIZE], due[DATE_STR_SIZE];
	const char *f[] = { "D",       id,     t->done ? "1" : "0", c, due,
			    t->ticket, t->text };

	snprintf(id, sizeof(id), "%lu", t->id);
	date_fmt(t->created, c);
	date_fmt(t->due, due);
	return emit(fp, sb, f, ARRAY_SIZE(f));
}

static int write_all(const struct store *st, FILE *fp)
{
	char next[24];
	const char *meta[] = { "M", "next_todo", next };
	struct sb sb;
	size_t i;
	int err;

	sb_init(&sb);
	snprintf(next, sizeof(next), "%lu", st->next_todo);
	err = fprintf(fp, "%s%d\n", FORMAT_MAGIC, FORMAT_VERSION) < 0 ? -EIO :
									0;
	if (!err)
		err = emit(fp, &sb, meta, ARRAY_SIZE(meta));
	for (i = 0; i < st->tickets.len && !err; i++)
		err = save_ticket(fp, &sb, vec_at(&st->tickets, i));
	for (i = 0; i < st->entries.len && !err; i++)
		err = save_entry(fp, &sb, vec_at(&st->entries, i));
	for (i = 0; i < st->todos.len && !err; i++)
		err = save_todo(fp, &sb, vec_at(&st->todos, i));
	sb_free(&sb);
	return err;
}

/* "<path><suffix>" as a new string. */
static char *path_with(const char *path, const char *suffix)
{
	size_t n = strlen(path), m = strlen(suffix);
	char *p = mem_alloc(n + m + 1);

	if (p) {
		memcpy(p, path, n);
		memcpy(p + n, suffix, m + 1);
	}
	return p;
}

static int errno_or_eio(void)
{
	return errno ? -errno : -EIO;
}

/* Copy @src to @dst; a missing source is fine (first save has no .bak). */
static int copy_file(const char *src, const char *dst)
{
	char buf[COPY_CHUNK];
	FILE *in = platform_fopen(src, "rb"), *out;
	size_t n;
	int err = 0;

	if (!in)
		return errno == ENOENT ? 0 : errno_or_eio();
	out = platform_fopen(dst, "wb");
	if (!out) {
		err = errno_or_eio();
		fclose(in);
		return err;
	}
	while (!err && (n = fread(buf, 1, sizeof(buf), in)) > 0)
		if (fwrite(buf, 1, n, out) != n)
			err = -EIO;
	if (ferror(in))
		err = -EIO;
	if (fclose(out) != 0)
		err = err ? err : -EIO;
	fclose(in);
	return err;
}

/* Write @st to the already-named temporary file and sync it to disk. */
static int write_tmp(const struct store *st, const char *tmp)
{
	FILE *fp = platform_fopen(tmp, "wb");
	int err;

	if (!fp)
		return errno_or_eio();
	err = write_all(st, fp);
	if (!err)
		err = platform_fsync(fp);
	if (fclose(fp) != 0 && !err)
		err = -EIO;
	return err;
}

int store_save(const struct store *st)
{
	char *tmp, *bak;
	int err;

	if (!st->path)
		return -EINVAL;
	tmp = path_with(st->path, ".tmp");
	bak = path_with(st->path, ".bak");
	if (!tmp || !bak) {
		err = -ENOMEM;
		goto out_free;
	}
	err = write_tmp(st, tmp);
	if (!err)
		err = copy_file(st->path, bak);
	if (!err)
		err = platform_replace_file(tmp, st->path);
	if (err)
		platform_remove(tmp);
out_free:
	free(tmp);
	free(bak);
	return err;
}
