/* SPDX-License-Identifier: MIT */
#include <stdlib.h>
#include <string.h>

#include "report.h"

#define NO_EPIC	       "(no epic)"
#define BAR_WIDTH      30
#define TABLE_MAX_COLS 8

static const char *const weekday_name[] = {
	"Monday", "Tuesday",  "Wednesday", "Thursday",
	"Friday", "Saturday", "Sunday",
};

/* ANSI colours (SGR parameters). */
#define SGR_BOLD   "1"
#define SGR_DIM	   "2"
#define SGR_RED	   "31"
#define SGR_GREEN  "32"
#define SGR_YELLOW "33"
#define SGR_CYAN   "36"

static int out_status(const struct out *o)
{
	return ferror(o->fp) ? -EIO : 0;
}

static void paint_on(const struct out *o, const char *sgr)
{
	if (o->color && sgr)
		fprintf(o->fp, "\x1b[%sm", sgr);
}

static void paint_off(const struct out *o, const char *sgr)
{
	if (o->color && sgr)
		fputs("\x1b[0m", o->fp);
}

static void paint(const struct out *o, const char *sgr, const char *text)
{
	paint_on(o, sgr);
	fputs(text, o->fp);
	paint_off(o, sgr);
}

static const char *status_sgr(enum status s)
{
	switch (s) {
	case ST_OPEN:
		return SGR_YELLOW;
	case ST_PROGRESS:
		return SGR_CYAN;
	case ST_DONE:
		return SGR_GREEN;
	default:
		return SGR_DIM;
	}
}

static void spaces(FILE *fp, size_t n)
{
	fprintf(fp, "%*s", (int)n, "");
}

/* ---- tables --------------------------------------------------------------
 *
 * Columns are sized to their widest cell, measured in code points so that
 * UTF-8 text lines up.  Colour is applied after padding is worked out, so
 * escape sequences never disturb the alignment.
 */

struct cell {
	char *text;
	const char *sgr;
};

struct col {
	const char *title;
	size_t max; /* longer text is cut with "..."; 0 = no limit */
	bool right;
};

struct table {
	const struct col *cols;
	size_t ncols;
	struct vec rows; /* struct cell *, ncols of them each */
};

static void table_init(struct table *t, const struct col *cols, size_t n)
{
	t->cols = cols;
	t->ncols = n;
	vec_init(&t->rows, sizeof(struct cell *));
}

static void table_free(struct table *t)
{
	size_t r, c;

	for (r = 0; r < t->rows.len; r++) {
		struct cell *row = *(struct cell **)vec_at(&t->rows, r);

		for (c = 0; c < t->ncols; c++)
			free(row[c].text);
		free(row);
	}
	vec_free(&t->rows);
}

/* Copy @s for display: control characters become spaces and text wider
 * than @max code points is cut and ends in "...". */
static char *fit(const char *s, size_t max)
{
	size_t width = str_width(s), keep = 0, bytes = 0;
	char *out, *p;

	if (max && width > max) {
		keep = max - 3;
		for (; s[bytes]; bytes++)
			if (((unsigned char)s[bytes] & 0xC0) != 0x80 &&
			    keep-- == 0)
				break;
		out = mem_alloc(bytes + 4);
		if (!out)
			return NULL;
		memcpy(out, s, bytes);
		strcpy(out + bytes, "...");
	} else {
		out = str_dup(s);
		if (!out)
			return NULL;
	}
	for (p = out; *p; p++)
		if ((unsigned char)*p < 0x20)
			*p = ' ';
	return out;
}

static int table_add(struct table *t, const char *const *cells)
{
	struct cell *row = mem_alloc(t->ncols * sizeof(*row));
	size_t i;
	int err;

	if (!row)
		return -ENOMEM;
	for (i = 0; i < t->ncols; i++) {
		row[i].sgr = NULL;
		row[i].text = fit(cells[i], t->cols[i].max);
		if (!row[i].text)
			goto out_free;
	}
	err = vec_push(&t->rows, &row);
	if (err)
		goto out_free_cells;
	return 0;

out_free:
	err = -ENOMEM;
out_free_cells:
	while (i--)
		free(row[i].text);
	free(row);
	return err;
}

/* Colour one cell of the row added last. */
static void table_style(struct table *t, size_t col, const char *sgr)
{
	struct cell *row = *(struct cell **)vec_at(&t->rows, t->rows.len - 1);

	row[col].sgr = sgr;
}

static void print_cell(const struct out *o, const struct col *c,
		       const struct cell *cell, size_t width, bool last)
{
	size_t pad = width - str_width(cell->text);

	if (c->right)
		spaces(o->fp, pad);
	paint(o, cell->sgr, cell->text);
	if (!c->right && !last)
		spaces(o->fp, pad);
	if (!last)
		fputs("  ", o->fp);
}

static void table_print(const struct table *t, const struct out *o)
{
	size_t w[TABLE_MAX_COLS], r, c, n;

	for (c = 0; c < t->ncols; c++)
		w[c] = str_width(t->cols[c].title);
	for (r = 0; r < t->rows.len; r++) {
		const struct cell *row = *(struct cell **)vec_at(&t->rows, r);

		for (c = 0; c < t->ncols; c++) {
			n = str_width(row[c].text);
			if (n > w[c])
				w[c] = n;
		}
	}
	for (c = 0; c < t->ncols; c++) {
		struct cell head = { (char *)t->cols[c].title, SGR_BOLD };

		print_cell(o, &t->cols[c], &head, w[c], c + 1 == t->ncols);
	}
	fputc('\n', o->fp);
	for (c = 0; c < t->ncols; c++) {
		for (n = 0; n < w[c]; n++)
			fputc('-', o->fp);
		fputs(c + 1 == t->ncols ? "\n" : "  ", o->fp);
	}
	for (r = 0; r < t->rows.len; r++) {
		const struct cell *row = *(struct cell **)vec_at(&t->rows, r);

		for (c = 0; c < t->ncols; c++)
			print_cell(o, &t->cols[c], &row[c], w[c],
				   c + 1 == t->ncols);
		fputc('\n', o->fp);
	}
}

/* ---- tickets and todos ---------------------------------------------------- */

int report_tickets(const struct out *o, const struct vec *sel)
{
	static const struct col cols[] = {
		{ "ID", 0, false },	   { "Status", 0, false },
		{ "Epic", 20, false },	   { "Summary", 52, false },
		{ "Assignee", 14, false }, { "Updated", 0, false },
	};
	struct table t;
	size_t i;
	int err = 0;

	if (sel->len == 0) {
		fputs("No tickets found.\n", o->fp);
		return out_status(o);
	}
	table_init(&t, cols, ARRAY_SIZE(cols));
	for (i = 0; i < sel->len && !err; i++) {
		const struct ticket *tk = *(struct ticket **)vec_at(sel, i);
		char upd[DATE_STR_SIZE];
		const char *row[6];

		date_fmt(tk->updated, upd);
		row[0] = tk->id;
		row[1] = status_name(tk->status);
		row[2] = tk->epic;
		row[3] = tk->summary;
		row[4] = tk->assignee;
		row[5] = upd;
		err = table_add(&t, row);
		if (!err)
			table_style(&t, 1, status_sgr(tk->status));
	}
	if (!err) {
		table_print(&t, o);
		fprintf(o->fp, "\n%zu ticket%s\n", sel->len,
			sel->len == 1 ? "" : "s");
	}
	table_free(&t);
	return err ? err : out_status(o);
}

static void field(const struct out *o, const char *label, const char *value)
{
	paint(o, SGR_BOLD, label);
	fprintf(o->fp, "%*s%s\n", (int)(12 - strlen(label)), "",
		*value ? value : "-");
}

int report_ticket(const struct out *o, const struct ticket *t)
{
	char c[DATE_STR_SIZE], u[DATE_STR_SIZE], r[DATE_STR_SIZE];

	date_fmt(t->created, c);
	date_fmt(t->updated, u);
	date_fmt(t->resolved, r);
	field(o, "ID", t->id);
	field(o, "Summary", t->summary);
	field(o, "Epic", t->epic);
	paint(o, SGR_BOLD, "Status");
	fprintf(o->fp, "      ");
	paint(o, status_sgr(t->status), status_name(t->status));
	fputc('\n', o->fp);
	field(o, "Assignee", t->assignee);
	field(o, "Reporter", t->reporter);
	field(o, "Created", c);
	field(o, "Updated", u);
	field(o, "Resolved", r);
	return out_status(o);
}

int report_todos(const struct out *o, const struct vec *sel, struct date today)
{
	static const struct col cols[] = {
		{ "ID", 0, true },     { "Done", 0, false },
		{ "Due", 0, false },   { "Ticket", 0, false },
		{ "Text", 70, false },
	};
	struct table t;
	size_t i;
	int err = 0;

	if (sel->len == 0) {
		fputs("No TODOs.\n", o->fp);
		return out_status(o);
	}
	table_init(&t, cols, ARRAY_SIZE(cols));
	for (i = 0; i < sel->len && !err; i++) {
		const struct todo *td = *(struct todo **)vec_at(sel, i);
		char id[24], due[DATE_STR_SIZE];
		const char *row[5];

		snprintf(id, sizeof(id), "%lu", td->id);
		date_fmt(td->due, due);
		row[0] = id;
		row[1] = td->done ? "[x]" : "[ ]";
		row[2] = due;
		row[3] = td->ticket;
		row[4] = td->text;
		err = table_add(&t, row);
		if (err)
			break;
		if (td->done)
			table_style(&t, 1, SGR_GREEN);
		else if (date_is_set(td->due) && date_cmp(td->due, today) < 0)
			table_style(&t, 2, SGR_RED);
	}
	if (!err)
		table_print(&t, o);
	table_free(&t);
	return err ? err : out_status(o);
}

/* ---- days ----------------------------------------------------------------- */

/* Print @text with every line indented by @n spaces. */
static void print_indented(FILE *fp, const char *text, size_t n)
{
	spaces(fp, n);
	for (; *text; text++) {
		fputc(*text, fp);
		if (*text == '\n')
			spaces(fp, n);
	}
	fputc('\n', fp);
}

static void print_entry(const struct out *o, const struct store *st,
			const struct entry *e)
{
	size_t i;

	fprintf(o->fp, "  #%-3zu mood %d/%d", entry_index(st, e) + 1, e->mood,
		MOOD_MAX);
	if (e->achievement) {
		fputs("  ", o->fp);
		paint(o, SGR_YELLOW, "* achievement");
	}
	fputc('\n', o->fp);
	print_indented(o->fp, e->text, 6);
	if (e->achievement) {
		fputs("      ", o->fp);
		paint(o, SGR_YELLOW, "Achievement: ");
		print_indented(o->fp, e->note, 0);
	}
	if (e->tickets.len) {
		fputs("      Tickets: ", o->fp);
		for (i = 0; i < e->tickets.len; i++)
			fprintf(o->fp, "%s%s", i ? ", " : "",
				*(char **)vec_at(&e->tickets, i));
		fputc('\n', o->fp);
	}
}

static void print_todo_line(const struct out *o, const struct todo *t)
{
	char due[DATE_STR_SIZE];

	date_fmt(t->due, due);
	fprintf(o->fp, "    %s %lu  %s", t->done ? "[x]" : "[ ]", t->id,
		t->text);
	if (*due)
		fprintf(o->fp, "  (due %s)", due);
	if (*t->ticket)
		fprintf(o->fp, "  [%s]", t->ticket);
	fputc('\n', o->fp);
}

/* TODOs that belong to @day: created that day or due that day. */
static bool todo_on(const struct todo *t, struct date day)
{
	return date_cmp(t->created, day) == 0 ||
	       (date_is_set(t->due) && date_cmp(t->due, day) == 0);
}

static bool has_todos_on(const struct store *st, struct date day)
{
	size_t i;

	for (i = 0; i < st->todos.len; i++)
		if (todo_on(vec_at(&st->todos, i), day))
			return true;
	return false;
}

static int print_day_body(const struct out *o, const struct store *st,
			  struct date day)
{
	struct vec ents, tds;
	char buf[DATE_STR_SIZE];
	size_t i, shown;
	int err;

	date_fmt(day, buf);
	paint_on(o, SGR_BOLD);
	fprintf(o->fp, "== %s %s ==", weekday_name[date_weekday(day)], buf);
	paint_off(o, SGR_BOLD);
	fputc('\n', o->fp);

	vec_init(&ents, sizeof(struct entry *));
	err = entry_select(st, day, day, &ents);
	if (err)
		return err;
	for (i = 0; i < ents.len; i++)
		print_entry(o, st, *(struct entry **)vec_at(&ents, i));
	vec_free(&ents);

	vec_init(&tds, sizeof(struct todo *));
	err = todo_select(st, false, &tds);
	if (err)
		return err;
	for (i = 0, shown = 0; i < tds.len; i++) {
		const struct todo *t = *(struct todo **)vec_at(&tds, i);

		if (!todo_on(t, day))
			continue;
		if (!shown++)
			fputs("  TODOs\n", o->fp);
		print_todo_line(o, t);
	}
	vec_free(&tds);
	return out_status(o);
}

int report_day(const struct out *o, const struct store *st, struct date day)
{
	struct vec ents;
	char buf[DATE_STR_SIZE];
	int err;

	vec_init(&ents, sizeof(struct entry *));
	err = entry_select(st, day, day, &ents);
	if (err)
		return err;
	if (ents.len == 0 && !has_todos_on(st, day)) {
		date_fmt(day, buf);
		fprintf(o->fp, "Nothing logged for %s.\n", buf);
		vec_free(&ents);
		return out_status(o);
	}
	vec_free(&ents);
	return print_day_body(o, st, day);
}

int report_range(const struct out *o, const struct store *st, struct date from,
		 struct date to)
{
	long first = date_to_days(from), last = date_to_days(to), n;
	size_t days = 0;
	int err = 0;

	for (n = first; n <= last && !err; n++) {
		struct date day = date_from_days(n);
		struct vec ents;

		vec_init(&ents, sizeof(struct entry *));
		err = entry_select(st, day, day, &ents);
		if (!err && (ents.len || has_todos_on(st, day))) {
			if (days++)
				fputc('\n', o->fp);
			err = print_day_body(o, st, day);
		}
		vec_free(&ents);
	}
	if (!err && days == 0)
		fputs("Nothing logged in this period.\n", o->fp);
	return err ? err : out_status(o);
}

/* ---- summary ---------------------------------------------------------------- */

static int cmp_long(const void *a, const void *b)
{
	long x = *(const long *)a, y = *(const long *)b;

	return (x > y) - (x < y);
}

/* Add one ticket to the per-epic tallies (grouped ignoring case). */
static int count_epic(struct vec *epics, const char *name)
{
	struct epic_count ec;
	size_t i;
	int err;

	if (!*name)
		name = NO_EPIC;
	for (i = 0; i < epics->len; i++) {
		struct epic_count *e = vec_at(epics, i);

		if (str_ieq(e->name, name)) {
			e->n++;
			return 0;
		}
	}
	ec.name = str_dup(name);
	ec.n = 1;
	if (!ec.name)
		return -ENOMEM;
	err = vec_push(epics, &ec);
	if (err)
		free(ec.name);
	return err;
}

static int count_month(struct vec *months, struct date d)
{
	struct month_count mc;
	size_t i;

	for (i = 0; i < months->len; i++) {
		struct month_count *m = vec_at(months, i);

		if (m->y == d.y && m->m == d.m) {
			m->n++;
			return 0;
		}
	}
	mc.y = d.y;
	mc.m = d.m;
	mc.n = 1;
	return vec_push(months, &mc);
}

static int cmp_epic(const void *a, const void *b)
{
	const struct epic_count *x = a, *y = b;

	if (x->n != y->n)
		return x->n < y->n ? 1 : -1;
	return strcmp(x->name, y->name);
}

static int cmp_month(const void *a, const void *b)
{
	const struct month_count *x = a, *y = b;

	return x->y != y->y ? x->y - y->y : x->m - y->m;
}

static int count_tickets(const struct store *st, struct summary *s)
{
	size_t i;
	int err = 0;

	s->tickets = st->tickets.len;
	for (i = 0; i < st->tickets.len && !err; i++) {
		const struct ticket *t = vec_at(&st->tickets, i);

		s->by_status[t->status]++;
		err = count_epic(&s->epics, t->epic);
		if (!err && t->status == ST_DONE && date_is_set(t->resolved))
			err = count_month(&s->months, t->resolved);
	}
	if (s->epics.len)
		qsort(s->epics.data, s->epics.len, s->epics.esz, cmp_epic);
	if (s->months.len)
		qsort(s->months.data, s->months.len, s->months.esz, cmp_month);
	return err;
}

static bool has_day(const long *days, size_t n, long day)
{
	return n && bsearch(&day, days, n, sizeof(*days), cmp_long) != NULL;
}

/* Distinct logged days (as day numbers) are sorted, then the streak is
 * found by walking backwards from today (or yesterday). */
static int count_entries(const struct store *st, struct date today,
			 struct summary *s)
{
	struct vec days;
	size_t i, n = 0;
	long *d, cur;
	int err = 0;

	vec_init(&days, sizeof(long));
	for (i = 0; i < st->entries.len && !err; i++) {
		const struct entry *e = vec_at(&st->entries, i);
		long day = date_to_days(e->date);

		s->achievements += e->achievement;
		err = vec_push(&days, &day);
	}
	s->entries = st->entries.len;
	if (!err && days.len) {
		d = days.data;
		qsort(d, days.len, sizeof(*d), cmp_long);
		for (i = 0; i < days.len; i++)
			if (!n || d[n - 1] != d[i])
				d[n++] = d[i];
		s->days_logged = n;
		cur = date_to_days(today);
		if (!has_day(d, n, cur))
			cur--;
		for (; has_day(d, n, cur); cur--)
			s->streak++;
	}
	vec_free(&days);
	return err;
}

int summary_compute(const struct store *st, struct date today,
		    struct summary *s)
{
	size_t i;
	int err;

	memset(s, 0, sizeof(*s));
	vec_init(&s->epics, sizeof(struct epic_count));
	vec_init(&s->months, sizeof(struct month_count));
	for (i = 0; i < st->todos.len; i++)
		s->open_todos +=
			!((const struct todo *)vec_at(&st->todos, i))->done;
	err = count_tickets(st, s);
	if (!err)
		err = count_entries(st, today, s);
	if (err)
		summary_free(s);
	return err;
}

void summary_free(struct summary *s)
{
	size_t i;

	for (i = 0; i < s->epics.len; i++)
		free(((struct epic_count *)vec_at(&s->epics, i))->name);
	vec_free(&s->epics);
	vec_free(&s->months);
}

static void print_bar(FILE *fp, size_t n, size_t max)
{
	size_t len = max ? (n * BAR_WIDTH + max - 1) / max : 0, i;

	if (len)
		fputs("  ", fp);

	for (i = 0; i < len; i++)
		fputc('#', fp);
}

static void heading(const struct out *o, const char *text)
{
	fputc('\n', o->fp);
	paint(o, SGR_BOLD, text);
	fputc('\n', o->fp);
}

static void print_stat(const struct out *o, const char *label, size_t n,
		       const char *unit)
{
	fprintf(o->fp, "  %-16s %5zu%s\n", label, n, unit);
}

static void print_status_counts(const struct out *o, const struct summary *s)
{
	size_t max = 0, i;

	for (i = 0; i < ST_COUNT; i++)
		if (s->by_status[i] > max)
			max = s->by_status[i];
	for (i = 0; i < ST_COUNT; i++) {
		fprintf(o->fp, "  ");
		paint(o, status_sgr((enum status)i),
		      status_name((enum status)i));
		spaces(o->fp, 12 - strlen(status_name((enum status)i)));
		fprintf(o->fp, "%5zu", s->by_status[i]);
		print_bar(o->fp, s->by_status[i], max);
		fputc('\n', o->fp);
	}
}

static size_t max_month(const struct summary *s)
{
	size_t i, max = 0;

	for (i = 0; i < s->months.len; i++) {
		const struct month_count *m = vec_at(&s->months, i);

		if (m->n > max)
			max = m->n;
	}
	return max;
}

int report_summary(const struct out *o, const struct store *st,
		   struct date today)
{
	struct summary s;
	char buf[DATE_STR_SIZE];
	size_t i, max = 0;
	int err = summary_compute(st, today, &s);

	if (err)
		return err;
	date_fmt(today, buf);
	paint(o, SGR_BOLD, "Worklog summary");
	fprintf(o->fp, " (%s)\n", buf);

	heading(o, "Tickets by status");
	print_status_counts(o, &s);
	print_stat(o, "Total", s.tickets, "");

	heading(o, "Tickets by epic");
	if (!s.epics.len)
		fputs("  none\n", o->fp);
	for (i = 0; i < s.epics.len; i++) {
		const struct epic_count *e = vec_at(&s.epics, i);

		fprintf(o->fp, "  %-24.24s %5zu\n", e->name, e->n);
	}

	heading(o, "Resolved per month");
	if (!s.months.len)
		fputs("  none\n", o->fp);
	max = max_month(&s);
	for (i = 0; i < s.months.len; i++) {
		const struct month_count *m = vec_at(&s.months, i);

		fprintf(o->fp, "  %04d-%02d %5zu", m->y, m->m, m->n);
		print_bar(o->fp, m->n, max);
		fputc('\n', o->fp);
	}

	heading(o, "Work log");
	print_stat(o, "Days logged", s.days_logged, "");
	print_stat(o, "Log entries", s.entries, "");
	print_stat(o, "Achievements", s.achievements, "");
	print_stat(o, "Current streak", s.streak,
		   s.streak == 1 ? " day" : " days");
	print_stat(o, "Open TODOs", s.open_todos, "");
	summary_free(&s);
	return out_status(o);
}

/* ---- brag document ---------------------------------------------------------- */

struct brag_item {
	const char *epic; /* borrowed from the store */
	struct date date;
	bool achievement;
	char *text; /* owned Markdown for the bullet */
};

/* Alphabetical by epic with "no epic" last, then oldest first. */
static int cmp_brag(const void *a, const void *b)
{
	const struct brag_item *x = a, *y = b;
	int d;

	if (!*x->epic != !*y->epic)
		return *x->epic ? -1 : 1;
	d = strcmp(x->epic, y->epic);
	if (d)
		return d;
	d = date_cmp(x->date, y->date);
	return d ? d : strcmp(x->text, y->text);
}

/* The same epic spelled with different case must group together. */
static const char *canonical_epic(const struct store *st, const char *epic)
{
	size_t i;

	for (i = 0; i < st->tickets.len; i++) {
		const struct ticket *t = vec_at(&st->tickets, i);

		if (str_ieq(t->epic, epic))
			return t->epic;
	}
	return epic;
}

static int add_resolved(const struct store *st, const struct ticket *t,
			struct vec *items)
{
	struct brag_item it;
	struct sb sb;
	int err;

	it.epic = canonical_epic(st, t->epic);
	it.date = t->resolved;
	it.achievement = false;
	sb_init(&sb);
	err = sb_addf(&sb, "**%s** - %s", t->id, t->summary);
	if (err)
		goto out_free;
	it.text = sb_detach(&sb);
	if (!it.text) {
		err = -ENOMEM;
		goto out_free;
	}
	err = vec_push(items, &it);
	if (err)
		free(it.text);
out_free:
	sb_free(&sb);
	return err;
}

/* Epic of the first linked ticket that is in the store, else "". */
static const char *entry_epic(const struct store *st, const struct entry *e)
{
	const struct ticket *t;
	size_t i;

	for (i = 0; i < e->tickets.len; i++) {
		t = ticket_find(st, *(char **)vec_at(&e->tickets, i));
		if (t)
			return canonical_epic(st, t->epic);
	}
	return "";
}

static int add_achievement(const struct store *st, const struct entry *e,
			   struct vec *items)
{
	struct brag_item it;
	struct sb sb;
	size_t i;
	int err;

	it.epic = entry_epic(st, e);
	it.date = e->date;
	it.achievement = true;
	sb_init(&sb);
	err = sb_adds(&sb, e->note);
	for (i = 0; i < e->tickets.len && !err; i++)
		err = sb_addf(&sb, "%s%s", i ? ", " : " (",
			      *(char **)vec_at(&e->tickets, i));
	if (!err && e->tickets.len)
		err = sb_addc(&sb, ')');
	if (err)
		goto out_free;
	for (i = 0; i < sb.len; i++) /* one bullet is one line */
		if (sb.buf[i] == '\n' || sb.buf[i] == '\r')
			sb.buf[i] = ' ';
	it.text = sb_detach(&sb);
	if (!it.text) {
		err = -ENOMEM;
		goto out_free;
	}
	err = vec_push(items, &it);
	if (err)
		free(it.text);
out_free:
	sb_free(&sb);
	return err;
}

static int gather_brag(const struct store *st, struct vec *items)
{
	size_t i;
	int err = 0;

	for (i = 0; i < st->tickets.len && !err; i++) {
		const struct ticket *t = vec_at(&st->tickets, i);

		if (t->status == ST_DONE && date_is_set(t->resolved))
			err = add_resolved(st, t, items);
	}
	for (i = 0; i < st->entries.len && !err; i++) {
		const struct entry *e = vec_at(&st->entries, i);

		if (e->achievement)
			err = add_achievement(st, e, items);
	}
	return err;
}

static void print_brag_items(FILE *fp, const struct vec *items)
{
	const struct brag_item *prev = NULL;
	char d[DATE_STR_SIZE];
	size_t i;

	for (i = 0; i < items->len; i++) {
		const struct brag_item *it = vec_at(items, i);
		bool new_epic = !prev || strcmp(prev->epic, it->epic) != 0;
		bool new_month = new_epic || prev->date.y != it->date.y ||
				 prev->date.m != it->date.m;

		if (new_epic)
			fprintf(fp, "\n## %s\n",
				*it->epic ? it->epic : "No epic");
		if (new_month)
			fprintf(fp, "\n### %04d-%02d\n\n", it->date.y,
				it->date.m);
		date_fmt(it->date, d);
		fprintf(fp, "- %s - %s: %s\n", d,
			it->achievement ? "Achievement" : "Resolved", it->text);
		prev = it;
	}
}

int report_brag(const struct store *st, FILE *fp, struct date today)
{
	struct vec items;
	char d[DATE_STR_SIZE];
	size_t i;
	int err;

	vec_init(&items, sizeof(struct brag_item));
	err = gather_brag(st, &items);
	if (!err) {
		date_fmt(today, d);
		fprintf(fp, "# Brag document\n\nGenerated on %s.\n", d);
		if (items.len == 0)
			fputs("\n_Nothing to show yet._\n", fp);
		else
			qsort(items.data, items.len, items.esz, cmp_brag);
		print_brag_items(fp, &items);
		err = ferror(fp) ? -EIO : 0;
	}
	for (i = 0; i < items.len; i++)
		free(((struct brag_item *)vec_at(&items, i))->text);
	vec_free(&items);
	return err;
}
