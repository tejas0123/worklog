/* SPDX-License-Identifier: MIT */
/*
 * commands.c - the leaf commands and the command table.
 *
 * Every handler has the same shape:
 *   1. parse and validate the arguments (args_parse(), arg_*());
 *   2. load the data file;
 *   3. do the work through the model functions;
 *   4. save and print a one-line confirmation;
 *   out: release what was allocated and return 0 or a negative errno.
 */
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "cli.h"
#include "csv.h"
#include "platform.h"

#define MOOD_DEFAULT 3

/* ---- shared helpers ----------------------------------------------------------- */

/* Join positional words with single spaces so that quotes are optional. */
static char *join_words(const char *const *w, size_t n)
{
	struct sb sb;
	size_t i;
	int err = 0;

	sb_init(&sb);
	for (i = 0; i < n && !err; i++)
		err = sb_addf(&sb, "%s%s", i ? " " : "", w[i]);
	if (err) {
		sb_free(&sb);
		return NULL;
	}
	return sb_detach(&sb);
}

static int arg_status(const struct cmd *self, const char *s, enum status *out)
{
	if (status_parse(s, out))
		return usage_err(self,
				 "invalid status '%s' (use open, in-progress, "
				 "done or canceled)",
				 s);
	return 0;
}

static int arg_ticket_id(const struct cmd *self, const char *id)
{
	if (!ticket_id_valid(id))
		return usage_err(self,
				 "invalid ticket ID '%s' (expected something "
				 "like ISW-123)",
				 id);
	return 0;
}

static int arg_id(const struct cmd *self, const char *s, unsigned long *out)
{
	long v;

	if (str_to_long(s, 1, LONG_MAX, &v))
		return usage_err(self, "invalid TODO number '%s'", s);
	*out = (unsigned long)v;
	return 0;
}

/* Explain why the model refused a ticket the user typed in. */
static int ticket_input_err(const struct cmd *self, int err, const char *id)
{
	if (err == -ENOMEM)
		return cli_err(err, "out of memory");
	if (arg_ticket_id(self, id))
		return -EINVAL;
	return usage_err(self,
			 "invalid ticket: the summary is required and every "
			 "field must be at most %d characters without line "
			 "breaks",
			 TICKET_FIELD_MAX);
}

/* ---- ticket ------------------------------------------------------------------- */

/* The ID as stored (upper case), whatever the user typed. */
static const char *canonical_id(const struct cli *c, const char *typed)
{
	const struct ticket *t = ticket_find(&c->st, typed);

	return t ? t->id : typed;
}

static int cmd_ticket_add(struct cli *c, const struct cmd *self, int argc,
			  char **argv)
{
	enum { A_EPIC, A_STATUS, A_ASSIGNEE, A_REPORTER };
	static const struct optspec spec[] = {
		[A_EPIC] = { "epic", true, false },
		[A_STATUS] = { "status", true, false },
		[A_ASSIGNEE] = { "assignee", true, false },
		[A_REPORTER] = { "reporter", true, false },
	};
	enum status status = ST_OPEN;
	struct ticket t;
	struct args a;
	char *summary = NULL;
	int err;

	err = args_parse(self, argc, argv, spec, ARRAY_SIZE(spec), 2,
			 ARGS_MAX_POS, &a);
	if (err || a.help)
		goto out;
	if (a.opt[A_STATUS]) {
		err = arg_status(self, a.opt[A_STATUS], &status);
		if (err)
			goto out;
	}
	err = cli_load(c);
	if (err)
		goto out;
	summary = join_words(a.pos + 1, a.npos - 1);
	if (!summary) {
		err = cli_err(-ENOMEM, "out of memory");
		goto out;
	}
	err = ticket_new(&t, a.pos[0], summary, a.opt[A_EPIC],
			 a.opt[A_ASSIGNEE], a.opt[A_REPORTER], status,
			 c->today);
	if (err) {
		err = ticket_input_err(self, err, a.pos[0]);
		goto out;
	}
	err = ticket_add(&c->st, &t);
	if (err == -EEXIST)
		err = cli_err(err,
			      "ticket %s already exists (change it with "
			      "'ticket edit')",
			      a.pos[0]);
	else if (err)
		err = cli_err(err, "out of memory");
	if (!err)
		err = cli_save(c);
	if (!err)
		fprintf(c->out.fp, "Added ticket %s.\n",
			canonical_id(c, a.pos[0]));
out:
	free(summary);
	args_free(&a);
	return err;
}

static int cmd_ticket_edit(struct cli *c, const struct cmd *self, int argc,
			   char **argv)
{
	enum {
		A_SUMMARY,
		A_EPIC,
		A_STATUS,
		A_ASSIGNEE,
		A_REPORTER,
		A_RESOLVED
	};
	static const struct optspec spec[] = {
		[A_SUMMARY] = { "summary", true, false },
		[A_EPIC] = { "epic", true, false },
		[A_STATUS] = { "status", true, false },
		[A_ASSIGNEE] = { "assignee", true, false },
		[A_REPORTER] = { "reporter", true, false },
		[A_RESOLVED] = { "resolved", true, false },
	};
	struct ticket_patch p = { .status = -1 };
	enum status status;
	struct args a;
	size_t i, given = 0;
	int err;

	err = args_parse(self, argc, argv, spec, ARRAY_SIZE(spec), 1, 1, &a);
	if (err || a.help)
		goto out;
	for (i = 0; i < ARRAY_SIZE(spec); i++)
		given += a.opt[i] != NULL;
	if (!given) {
		err = usage_err(self, "nothing to change");
		goto out;
	}
	p.summary = a.opt[A_SUMMARY];
	p.epic = a.opt[A_EPIC];
	p.assignee = a.opt[A_ASSIGNEE];
	p.reporter = a.opt[A_REPORTER];
	if (a.opt[A_STATUS]) {
		err = arg_status(self, a.opt[A_STATUS], &status);
		p.status = (int)status;
	}
	if (!err && a.opt[A_RESOLVED])
		err = arg_date(self, "resolved date", a.opt[A_RESOLVED],
			       &p.resolved);
	if (!err)
		err = cli_load(c);
	if (err)
		goto out;
	err = ticket_edit(&c->st, a.pos[0], &p, c->today);
	if (err == -ENOENT)
		err = cli_err(err, "no such ticket '%s'", a.pos[0]);
	else if (err == -EINVAL)
		err = usage_err(self,
				"cannot apply that change (empty summary, "
				"over-long field, or a resolved date on an "
				"open ticket)");
	if (!err)
		err = cli_save(c);
	if (!err)
		fprintf(c->out.fp, "Updated ticket %s.\n",
			canonical_id(c, a.pos[0]));
out:
	args_free(&a);
	return err;
}

static int cmd_ticket_rm(struct cli *c, const struct cmd *self, int argc,
			 char **argv)
{
	struct args a;
	int err = args_parse(self, argc, argv, NULL, 0, 1, 1, &a);

	if (err || a.help)
		goto out;
	err = cli_load(c);
	if (err)
		goto out;
	err = ticket_rm(&c->st, a.pos[0]);
	if (err == -ENOENT)
		err = cli_err(err, "no such ticket '%s'", a.pos[0]);
	if (!err)
		err = cli_save(c);
	if (!err)
		fprintf(c->out.fp, "Removed ticket %s.\n", a.pos[0]);
out:
	args_free(&a);
	return err;
}

static int cmd_ticket_ls(struct cli *c, const struct cmd *self, int argc,
			 char **argv)
{
	enum { A_STATUS, A_EPIC, A_SEARCH };
	static const struct optspec spec[] = {
		[A_STATUS] = { "status", true, false },
		[A_EPIC] = { "epic", true, false },
		[A_SEARCH] = { "search", true, false },
	};
	struct ticket_filter f = { .status = -1 };
	enum status status;
	struct vec sel;
	struct args a;
	int err;

	vec_init(&sel, sizeof(struct ticket *));
	err = args_parse(self, argc, argv, spec, ARRAY_SIZE(spec), 0, 0, &a);
	if (err || a.help)
		goto out;
	if (a.opt[A_STATUS]) {
		err = arg_status(self, a.opt[A_STATUS], &status);
		f.status = (int)status;
	}
	f.epic = a.opt[A_EPIC];
	f.keyword = a.opt[A_SEARCH];
	if (!err)
		err = cli_load(c);
	if (err)
		goto out;
	err = ticket_select(&c->st, &f, &sel);
	if (!err)
		err = report_tickets(&c->out, &sel);
	if (err)
		err = cli_err(err, "cannot list tickets: %s", strerror(-err));
out:
	vec_free(&sel);
	args_free(&a);
	return err;
}

static int cmd_ticket_show(struct cli *c, const struct cmd *self, int argc,
			   char **argv)
{
	const struct ticket *t;
	struct args a;
	int err = args_parse(self, argc, argv, NULL, 0, 1, 1, &a);

	if (err || a.help)
		goto out;
	err = cli_load(c);
	if (err)
		goto out;
	t = ticket_find(&c->st, a.pos[0]);
	if (!t)
		err = cli_err(-ENOENT, "no such ticket '%s'", a.pos[0]);
	else
		err = report_ticket(&c->out, t);
out:
	args_free(&a);
	return err;
}

/* ---- log ----------------------------------------------------------------------- */

/* Tell the user about links to tickets we do not track (yet). */
static void warn_unknown_tickets(const struct cli *c, const struct vec *ids)
{
	size_t i;

	for (i = 0; i < ids->len; i++) {
		const char *id = *(const char **)vec_at(ids, i);

		if (!ticket_find(&c->st, id))
			fprintf(cli_err_stream(),
				"worklog: note: %s is not in the ticket list\n",
				id);
	}
}

static int check_log_args(const struct cmd *self, const struct args *a,
			  int date_opt, int mood_opt, struct date *date,
			  long *mood)
{
	size_t i;
	int err = 0;

	*mood = MOOD_DEFAULT;
	if (a->opt[mood_opt] &&
	    str_to_long(a->opt[mood_opt], MOOD_MIN, MOOD_MAX, mood))
		return usage_err(self,
				 "mood must be a whole number from %d to %d",
				 MOOD_MIN, MOOD_MAX);
	if (a->opt[date_opt])
		err = arg_date(self, "date", a->opt[date_opt], date);
	for (i = 0; i < a->rep.len && !err; i++)
		err = arg_ticket_id(self, *(const char **)vec_at(&a->rep, i));
	return err;
}

static int cmd_log_add(struct cli *c, const struct cmd *self, int argc,
		       char **argv)
{
	enum { A_DATE, A_MOOD, A_ACHIEVEMENT, A_TICKET };
	static const struct optspec spec[] = {
		[A_DATE] = { "date", true, false },
		[A_MOOD] = { "mood", true, false },
		[A_ACHIEVEMENT] = { "achievement", true, false },
		[A_TICKET] = { "ticket", true, true },
	};
	struct entry e;
	struct date date;
	struct args a;
	char *text = NULL;
	long mood;
	int err;

	err = args_parse(self, argc, argv, spec, ARRAY_SIZE(spec), 1,
			 ARGS_MAX_POS, &a);
	if (err || a.help)
		goto out;
	date = c->today;
	err = check_log_args(self, &a, A_DATE, A_MOOD, &date, &mood);
	if (!err)
		err = cli_load(c);
	if (err)
		goto out;
	text = join_words(a.pos, a.npos);
	if (!text) {
		err = cli_err(-ENOMEM, "out of memory");
		goto out;
	}
	err = entry_new(&e, date, (int)mood, a.opt[A_ACHIEVEMENT], text,
			a.rep.data, a.rep.len);
	if (err == -EINVAL)
		err = usage_err(self, "the text (and achievement note, if "
				      "given) must not be empty");
	if (err)
		goto out;
	err = entry_add(&c->st, &e);
	if (!err)
		err = cli_save(c);
	if (!err) {
		warn_unknown_tickets(c, &a.rep);
		fprintf(c->out.fp, "Logged entry #%zu.\n", c->st.entries.len);
	}
out:
	free(text);
	args_free(&a);
	return err;
}

static int cmd_log_rm(struct cli *c, const struct cmd *self, int argc,
		      char **argv)
{
	struct args a;
	long n;
	int err = args_parse(self, argc, argv, NULL, 0, 1, 1, &a);

	if (err || a.help)
		goto out;
	if (str_to_long(a.pos[0], 1, LONG_MAX, &n)) {
		err = usage_err(self, "invalid entry number '%s'", a.pos[0]);
		goto out;
	}
	err = cli_load(c);
	if (err)
		goto out;
	err = entry_rm(&c->st, (size_t)n - 1);
	if (err == -ENOENT)
		err = cli_err(err, "no log entry #%ld", n);
	if (!err)
		err = cli_save(c);
	if (!err)
		fprintf(c->out.fp, "Removed entry #%ld.\n", n);
out:
	args_free(&a);
	return err;
}

/* ---- todo ---------------------------------------------------------------------- */

static int cmd_todo_add(struct cli *c, const struct cmd *self, int argc,
			char **argv)
{
	enum { A_DUE, A_TICKET };
	static const struct optspec spec[] = {
		[A_DUE] = { "due", true, false },
		[A_TICKET] = { "ticket", true, false },
	};
	struct date due = { 0, 0, 0 };
	struct todo t;
	struct args a;
	char *text = NULL;
	unsigned long id;
	int err;

	err = args_parse(self, argc, argv, spec, ARRAY_SIZE(spec), 1,
			 ARGS_MAX_POS, &a);
	if (err || a.help)
		goto out;
	if (a.opt[A_DUE])
		err = arg_date(self, "due date", a.opt[A_DUE], &due);
	if (!err && a.opt[A_TICKET])
		err = arg_ticket_id(self, a.opt[A_TICKET]);
	if (err)
		goto out;
	err = cli_load(c);
	if (err)
		goto out;
	text = join_words(a.pos, a.npos);
	if (!text) {
		err = cli_err(-ENOMEM, "out of memory");
		goto out;
	}
	err = todo_new(&t, text, due, a.opt[A_TICKET], c->today);
	if (err == -EINVAL)
		err = usage_err(self, "the TODO text must be 1-%d characters",
				TODO_TEXT_MAX);
	if (err)
		goto out;
	err = todo_add(&c->st, &t, &id);
	if (!err)
		err = cli_save(c);
	if (!err)
		fprintf(c->out.fp, "Added TODO %lu.\n", id);
out:
	free(text);
	args_free(&a);
	return err;
}

static int cmd_todo_ls(struct cli *c, const struct cmd *self, int argc,
		       char **argv)
{
	enum { A_ALL };
	static const struct optspec spec[] = {
		[A_ALL] = { "all", false, false },
	};
	struct vec sel;
	struct args a;
	int err;

	vec_init(&sel, sizeof(struct todo *));
	err = args_parse(self, argc, argv, spec, ARRAY_SIZE(spec), 0, 0, &a);
	if (err || a.help)
		goto out;
	err = cli_load(c);
	if (err)
		goto out;
	err = todo_select(&c->st, a.opt[A_ALL] == NULL, &sel);
	if (!err)
		err = report_todos(&c->out, &sel, c->today);
	if (err)
		err = cli_err(err, "cannot list TODOs: %s", strerror(-err));
out:
	vec_free(&sel);
	args_free(&a);
	return err;
}

/* "todo done" and "todo rm" differ only in the action and the wording. */
static int todo_by_id(struct cli *c, const struct cmd *self, int argc,
		      char **argv, int (*act)(struct store *, unsigned long),
		      const char *verb)
{
	struct args a;
	unsigned long id = 0;
	int err = args_parse(self, argc, argv, NULL, 0, 1, 1, &a);

	if (err || a.help)
		goto out;
	err = arg_id(self, a.pos[0], &id);
	if (!err)
		err = cli_load(c);
	if (err)
		goto out;
	err = act(&c->st, id);
	if (err == -ENOENT)
		err = cli_err(err, "no TODO number %lu", id);
	if (!err)
		err = cli_save(c);
	if (!err)
		fprintf(c->out.fp, "TODO %lu %s.\n", id, verb);
out:
	args_free(&a);
	return err;
}

static int cmd_todo_done(struct cli *c, const struct cmd *self, int argc,
			 char **argv)
{
	return todo_by_id(c, self, argc, argv, todo_done, "marked done");
}

static int cmd_todo_rm(struct cli *c, const struct cmd *self, int argc,
		       char **argv)
{
	return todo_by_id(c, self, argc, argv, todo_rm, "removed");
}

static int cmd_todo_carry(struct cli *c, const struct cmd *self, int argc,
			  char **argv)
{
	struct args a;
	size_t n;
	int err = args_parse(self, argc, argv, NULL, 0, 0, 0, &a);

	if (err || a.help)
		goto out;
	err = cli_load(c);
	if (err)
		goto out;
	n = todo_carry(&c->st, c->today);
	if (n)
		err = cli_save(c);
	if (!err)
		fprintf(c->out.fp, "Carried %zu TODO%s over to today.\n", n,
			n == 1 ? "" : "s");
out:
	args_free(&a);
	return err;
}

/* ---- view, summary --------------------------------------------------------------- */

/* Monday of the week that contains @d. */
static struct date week_start(struct date d)
{
	return date_add_days(d, -date_weekday(d));
}

static int view_month(struct cli *c, const struct cmd *self, const char *s)
{
	struct date first, last;
	int y, m;

	if (date_parse_month(s, &y, &m))
		return usage_err(self, "invalid month '%s' (expected YYYY-MM)",
				 s);
	first.y = last.y = y;
	first.m = last.m = m;
	first.d = 1;
	last.d = date_days_in_month(y, m);
	return report_range(&c->out, &c->st, first, last);
}

static int cmd_view(struct cli *c, const struct cmd *self, int argc,
		    char **argv)
{
	enum { A_WEEK, A_MONTH };
	static const struct optspec spec[] = {
		[A_WEEK] = { "week", false, false },
		[A_MONTH] = { "month", true, false },
	};
	struct date day = c->today, from;
	struct args a;
	int err;

	err = args_parse(self, argc, argv, spec, ARRAY_SIZE(spec), 0, 1, &a);
	if (err || a.help)
		goto out;
	if (a.opt[A_WEEK] && a.opt[A_MONTH]) {
		err = usage_err(self, "choose either --week or --month");
		goto out;
	}
	if (a.opt[A_MONTH] && a.npos) {
		err = usage_err(self, "a date cannot be combined with --month");
		goto out;
	}
	if (a.npos)
		err = arg_date(self, "date", a.pos[0], &day);
	if (err)
		goto out;
	err = cli_load(c);
	if (err)
		goto out;
	if (a.opt[A_MONTH]) {
		err = view_month(c, self, a.opt[A_MONTH]);
	} else if (a.opt[A_WEEK]) {
		from = week_start(day);
		err = report_range(&c->out, &c->st, from,
				   date_add_days(from, 6));
	} else {
		err = report_day(&c->out, &c->st, day);
	}
	if (err)
		err = cli_err(err, "cannot show the log: %s", strerror(-err));
out:
	args_free(&a);
	return err;
}

static int cmd_summary(struct cli *c, const struct cmd *self, int argc,
		       char **argv)
{
	struct args a;
	int err = args_parse(self, argc, argv, NULL, 0, 0, 0, &a);

	if (err || a.help)
		goto out;
	err = cli_load(c);
	if (err)
		goto out;
	err = report_summary(&c->out, &c->st, c->today);
	if (err)
		err = cli_err(err, "cannot summarise: %s", strerror(-err));
out:
	args_free(&a);
	return err;
}

/* ---- export, import --------------------------------------------------------------- */

/* "-" means standard output. */
static FILE *open_out(const char *path)
{
	return strcmp(path, "-") == 0 ? stdout : platform_fopen(path, "wb");
}

static int close_out(FILE *fp, const char *path)
{
	int bad = fp == stdout ? fflush(fp) : fclose(fp);

	return bad ? cli_err(-EIO, "cannot write '%s'", path) : 0;
}

static int export_to(struct cli *c, const struct cmd *self, int argc,
		     char **argv, bool brag)
{
	struct args a;
	FILE *fp;
	int cerr, err = args_parse(self, argc, argv, NULL, 0, 1, 1, &a);

	if (err || a.help)
		goto out;
	err = cli_load(c);
	if (err)
		goto out;
	fp = open_out(a.pos[0]);
	if (!fp) {
		err = cli_err(-errno, "cannot create '%s': %s", a.pos[0],
			      strerror(errno));
		goto out;
	}
	err = brag ? report_brag(&c->st, fp, c->today) :
		     csv_export_tickets(&c->st, fp);
	if (err)
		cli_err(err, "export failed: %s", strerror(-err));
	cerr = close_out(fp, a.pos[0]);
	err = err ? err : cerr;
	if (!err && fp != stdout)
		fprintf(c->out.fp, "Wrote %s.\n", a.pos[0]);
out:
	args_free(&a);
	return err;
}

static int cmd_export_brag(struct cli *c, const struct cmd *self, int argc,
			   char **argv)
{
	return export_to(c, self, argc, argv, true);
}

static int cmd_export_csv(struct cli *c, const struct cmd *self, int argc,
			  char **argv)
{
	return export_to(c, self, argc, argv, false);
}

static void print_import_result(const struct cli *c, const struct csv_result *r)
{
	fprintf(c->out.fp, "Imported %zu new and %zu updated ticket%s",
		r->added, r->updated, r->added + r->updated == 1 ? "" : "s");
	if (r->skipped)
		fprintf(c->out.fp, ", skipped %zu row%s", r->skipped,
			r->skipped == 1 ? "" : "s");
	fputs(".\n", c->out.fp);
	if (r->skipped)
		fprintf(c->out.fp, "First skipped: %s\n", r->first_error);
}

static int import_failed(int err, const char *path)
{
	switch (err) {
	case -EINVAL:
		return cli_err(err,
			       "'%s' needs a header row with at least "
			       "'Issue key' and 'Summary' columns",
			       path);
	case -EBADMSG:
		return cli_err(err,
			       "'%s' is not valid CSV (unterminated "
			       "quote?)",
			       path);
	default:
		return cli_err(err, "import failed: %s", strerror(-err));
	}
}

static int cmd_import(struct cli *c, const struct cmd *self, int argc,
		      char **argv)
{
	struct csv_result res;
	struct args a;
	FILE *fp = NULL;
	int err = args_parse(self, argc, argv, NULL, 0, 1, 1, &a);

	if (err || a.help)
		goto out;
	err = cli_load(c);
	if (err)
		goto out;
	fp = strcmp(a.pos[0], "-") == 0 ? stdin :
					  platform_fopen(a.pos[0], "rb");
	if (!fp) {
		err = cli_err(-errno, "cannot open '%s': %s", a.pos[0],
			      strerror(errno));
		goto out;
	}
	err = csv_import_tickets(&c->st, fp, c->today, &res);
	if (err) {
		/* The in-memory store may be half updated: never save it. */
		err = import_failed(err, a.pos[0]);
		goto out;
	}
	if (res.added || res.updated)
		err = cli_save(c);
	if (!err)
		print_import_result(c, &res);
out:
	if (fp && fp != stdin)
		fclose(fp);
	args_free(&a);
	return err;
}

/* ---- the command table -------------------------------------------------------------- */

static const struct cmd ticket_cmds[] = {
	{ "add", "ticket add ID SUMMARY [options]", "Add a ticket.",
	  "Options:\n"
	  "  --epic EPIC         epic the ticket belongs to\n"
	  "  --status STATUS     open (default), in-progress, done, canceled\n"
	  "  --assignee NAME\n"
	  "  --reporter NAME",
	  cmd_ticket_add, NULL, 0 },
	{ "edit", "ticket edit ID [options]", "Change fields of a ticket.",
	  "Options (give at least one):\n"
	  "  --summary TEXT\n"
	  "  --epic EPIC\n"
	  "  --status STATUS     open, in-progress, done, canceled\n"
	  "  --assignee NAME\n"
	  "  --reporter NAME\n"
	  "  --resolved DATE     resolution date of a closed ticket\n"
	  "\n"
	  "Closing a ticket records today as its resolution date; reopening\n"
	  "clears it.",
	  cmd_ticket_edit, NULL, 0 },
	{ "rm", "ticket rm ID", "Delete a ticket.",
	  "Log entries and TODOs that mention the ticket keep its ID as text.",
	  cmd_ticket_rm, NULL, 0 },
	{ "ls", "ticket ls [options]", "List tickets, sorted by ID.",
	  "Options (they combine):\n"
	  "  --status STATUS     only tickets in this status\n"
	  "  --epic EPIC         only tickets in this epic\n"
	  "  --search WORD       word in the ID, summary, epic or people",
	  cmd_ticket_ls, NULL, 0 },
	{ "show", "ticket show ID", "Show every field of one ticket.", NULL,
	  cmd_ticket_show, NULL, 0 },
};

static const struct cmd log_cmds[] = {
	{ "add", "log add [options] TEXT...", "Add a work log entry.",
	  "Options:\n"
	  "  --date DATE         day of the entry (default: today)\n"
	  "  --mood N            1 (awful) to 5 (great); default 3\n"
	  "  --achievement NOTE  mark the entry as an achievement\n"
	  "  --ticket ID         link a ticket; may be repeated\n"
	  "\n"
	  "Several entries per day are fine.",
	  cmd_log_add, NULL, 0 },
	{ "rm", "log rm N", "Delete log entry number N (see 'view').",
	  "Entries are numbered in the order they were added; the number is\n"
	  "shown as #N in 'view'. Later entries move up by one.",
	  cmd_log_rm, NULL, 0 },
};

static const struct cmd todo_cmds[] = {
	{ "add", "todo add [options] TEXT...", "Add a TODO.",
	  "Options:\n"
	  "  --due DATE          due date\n"
	  "  --ticket ID         linked ticket",
	  cmd_todo_add, NULL, 0 },
	{ "ls", "todo ls [--all]", "List open TODOs (--all includes done).",
	  NULL, cmd_todo_ls, NULL, 0 },
	{ "done", "todo done N", "Mark TODO number N as done.", NULL,
	  cmd_todo_done, NULL, 0 },
	{ "rm", "todo rm N", "Delete TODO number N.", NULL, cmd_todo_rm, NULL,
	  0 },
	{ "carry", "todo carry",
	  "Move unfinished TODOs from earlier days to today.",
	  "Run it at the start of the day. Items already dated today are left\n"
	  "alone, so running it twice is harmless.",
	  cmd_todo_carry, NULL, 0 },
};

static const struct cmd export_cmds[] = {
	{ "brag", "export brag FILE",
	  "Write resolved tickets and achievements as Markdown.",
	  "Grouped by epic and month. Use '-' as FILE for standard output.",
	  cmd_export_brag, NULL, 0 },
	{ "csv", "export csv FILE", "Write all tickets as CSV.",
	  "Use '-' as FILE for standard output.", cmd_export_csv, NULL, 0 },
};

static const struct cmd commands[] = {
	{ "ticket", "ticket <command> [args]",
	  "Add, edit, delete, list and show tickets.", NULL, NULL, ticket_cmds,
	  ARRAY_SIZE(ticket_cmds) },
	{ "log", "log <command> [args]", "Record what you did today.", NULL,
	  NULL, log_cmds, ARRAY_SIZE(log_cmds) },
	{ "todo", "todo <command> [args]", "Keep a TODO list.", NULL, NULL,
	  todo_cmds, ARRAY_SIZE(todo_cmds) },
	{ "view", "view [DATE] [--week | --month YYYY-MM]",
	  "Show what you logged on a day, a week or a month.",
	  "With no arguments, shows today. DATE is YYYY-MM-DD.\n"
	  "  --week              the Monday-Sunday week containing DATE (or "
	  "today)\n"
	  "  --month YYYY-MM     a whole month",
	  cmd_view, NULL, 0 },
	{ "summary", "summary", "Tickets by status and epic, streak, and more.",
	  NULL, cmd_summary, NULL, 0 },
	{ "export", "export <brag|csv> FILE",
	  "Export a Markdown brag document or CSV.", NULL, NULL, export_cmds,
	  ARRAY_SIZE(export_cmds) },
	{ "import", "import FILE.csv",
	  "Import tickets from a CSV file (such as a Jira export).",
	  "Columns are found by header name. Tickets that already exist are\n"
	  "updated, so you can re-import a fresh export. Use '-' for stdin.",
	  cmd_import, NULL, 0 },
};

const struct cmd cli_root = {
	"worklog",
	"[global options] <command> [args]",
	"A work log and ticket tracker for standups and reviews.\n"
	"Run without arguments for an interactive menu.",
	"Global options (before the command):\n"
	"  --file FILE    data file; default: $WORKLOG_FILE, then "
	"./worklog.dat\n"
	"  --no-color     never use colour (NO_COLOR is honoured too)\n"
	"  --today DATE   pretend today is DATE (YYYY-MM-DD); for testing\n"
	"  --version      print the version\n"
	"  -h, --help     print help (also works after any command)\n"
	"\n"
	"Exit status: 0 success, 1 failure, 2 usage error, 3 not found,\n"
	"4 corrupt data file, 5 out of memory, 6 already exists.",
	NULL,
	commands,
	ARRAY_SIZE(commands),
};
