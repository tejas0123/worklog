/* SPDX-License-Identifier: MIT */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "store.h"
#include "ticket.h"

#define NOT_FOUND ((size_t) - 1)

static const struct {
	const char *name;
	const char *token;
} status_info[ST_COUNT] = {
	[ST_OPEN] = { "Open", "open" },
	[ST_PROGRESS] = { "In Progress", "in-progress" },
	[ST_DONE] = { "Done", "done" },
	[ST_CANCELED] = { "Canceled", "canceled" },
};

const char *status_name(enum status s)
{
	return status_info[s].name;
}

const char *status_token(enum status s)
{
	return status_info[s].token;
}

/* Compare ignoring case, treating space and underscore like a hyphen. */
static bool token_eq(const char *s, const char *token)
{
	for (; *s && *token; s++, token++) {
		char c = (char)tolower((unsigned char)*s);

		if (c == ' ' || c == '_')
			c = '-';
		if (c != *token)
			return false;
	}
	return *s == *token;
}

int status_parse(const char *s, enum status *out)
{
	int i;

	for (i = 0; i < ST_COUNT; i++) {
		if (token_eq(s, status_info[i].token)) {
			*out = (enum status)i;
			return 0;
		}
	}
	/* Common spellings that are not worth an error message. */
	if (token_eq(s, "cancelled"))
		*out = ST_CANCELED;
	else if (token_eq(s, "inprogress"))
		*out = ST_PROGRESS;
	else
		return -EINVAL;
	return 0;
}

static bool has_any(const char *s, const char *const *words, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (str_icontains(s, words[i]))
			return true;
	return false;
}

enum status status_from_text(const char *s)
{
	static const char *const canceled[] = { "cancel",    "won't",
						"wont",	     "reject",
						"duplicate", "obsolete",
						"invalid" };
	static const char *const done[] = { "done",	"closed",   "resolved",
					    "complete", "released", "fixed" };
	static const char *const progress[] = { "progress", "review", "develop",
						"test",	    "verif",  "started",
						"doing" };

	/* Order matters: "Closed - Won't Fix" is a cancellation. */
	if (has_any(s, canceled, ARRAY_SIZE(canceled)))
		return ST_CANCELED;
	if (has_any(s, done, ARRAY_SIZE(done)))
		return ST_DONE;
	if (has_any(s, progress, ARRAY_SIZE(progress)))
		return ST_PROGRESS;
	return ST_OPEN;
}

bool status_is_closed(enum status s)
{
	return s == ST_DONE || s == ST_CANCELED;
}

bool ticket_id_valid(const char *id)
{
	const char *p = id;

	if (strlen(id) > TICKET_ID_MAX || !isalpha((unsigned char)*p))
		return false;
	while (isalnum((unsigned char)*p) || *p == '_')
		p++;
	if (*p++ != '-' || !isdigit((unsigned char)*p))
		return false;
	while (isdigit((unsigned char)*p))
		p++;
	return *p == '\0';
}

int ticket_cmp_id(const char *a, const char *b)
{
	const char *na = strchr(a, '-');
	const char *nb = strchr(b, '-');
	size_t la = na ? (size_t)(na - a) : strlen(a);
	size_t lb = nb ? (size_t)(nb - b) : strlen(b);
	size_t i, n = la < lb ? la : lb;
	unsigned long va, vb;

	for (i = 0; i < n; i++) {
		int d = toupper((unsigned char)a[i]) -
			toupper((unsigned char)b[i]);

		if (d)
			return d;
	}
	if (la != lb)
		return la < lb ? -1 : 1;
	if (!na || !nb)
		return strcmp(a, b);
	va = strtoul(na + 1, NULL, 10);
	vb = strtoul(nb + 1, NULL, 10);
	return (va > vb) - (va < vb);
}

/* ---- construction ------------------------------------------------------ */

/* Free-form one-line fields must not contain control characters: they
 * would wreck the table output. (The data file could escape them, but a
 * newline in an assignee name is always a mistake.) */
static bool field_ok(const char *s)
{
	if (strlen(s) > TICKET_FIELD_MAX)
		return false;
	for (; *s; s++)
		if ((unsigned char)*s < 0x20)
			return false;
	return true;
}

/* Copy @s (NULL counts as "") into *@dst after validating it. */
static int dup_field(char **dst, const char *s)
{
	if (!s)
		s = "";
	if (!field_ok(s))
		return -EINVAL;
	*dst = str_dup(s);
	return *dst ? 0 : -ENOMEM;
}

void ticket_free(struct ticket *t)
{
	free(t->id);
	free(t->summary);
	free(t->epic);
	free(t->assignee);
	free(t->reporter);
	memset(t, 0, sizeof(*t));
}

int ticket_new(struct ticket *t, const char *id, const char *summary,
	       const char *epic, const char *assignee, const char *reporter,
	       enum status status, struct date today)
{
	struct ticket nt;
	char *p;
	int err;

	if (!ticket_id_valid(id) || !summary || !*summary ||
	    !date_valid(today) || (unsigned)status >= ST_COUNT)
		return -EINVAL;
	memset(&nt, 0, sizeof(nt));
	err = dup_field(&nt.id, id);
	if (!err)
		err = dup_field(&nt.summary, summary);
	if (!err)
		err = dup_field(&nt.epic, epic);
	if (!err)
		err = dup_field(&nt.assignee, assignee);
	if (!err)
		err = dup_field(&nt.reporter, reporter);
	if (err) {
		ticket_free(&nt);
		return err;
	}
	for (p = nt.id; *p; p++)
		*p = (char)toupper((unsigned char)*p);
	nt.status = status;
	nt.created = today;
	nt.updated = today;
	if (status_is_closed(status))
		nt.resolved = today;
	*t = nt;
	return 0;
}

/* ---- store operations --------------------------------------------------- */

static size_t ticket_index(const struct store *st, const char *id)
{
	size_t i;

	for (i = 0; i < st->tickets.len; i++) {
		const struct ticket *t = vec_at(&st->tickets, i);

		if (str_ieq(t->id, id))
			return i;
	}
	return NOT_FOUND;
}

const struct ticket *ticket_find(const struct store *st, const char *id)
{
	size_t i = ticket_index(st, id);

	return i == NOT_FOUND ? NULL : vec_at(&st->tickets, i);
}

int ticket_add(struct store *st, struct ticket *t)
{
	int err = 0;

	if (ticket_index(st, t->id) != NOT_FOUND)
		err = -EEXIST;
	else
		err = vec_push(&st->tickets, t);
	if (err)
		ticket_free(t);
	return err;
}

int ticket_put(struct store *st, struct ticket *t, bool *replaced)
{
	size_t i = ticket_index(st, t->id);
	int err;

	if (replaced)
		*replaced = i != NOT_FOUND;
	if (i != NOT_FOUND) {
		ticket_free(vec_at(&st->tickets, i));
		*(struct ticket *)vec_at(&st->tickets, i) = *t;
		return 0;
	}
	err = vec_push(&st->tickets, t);
	if (err)
		ticket_free(t);
	return err;
}

int ticket_rm(struct store *st, const char *id)
{
	size_t i = ticket_index(st, id);

	if (i == NOT_FOUND)
		return -ENOENT;
	ticket_free(vec_at(&st->tickets, i));
	vec_remove(&st->tickets, i);
	return 0;
}

/* Work out the new status and check the patch makes sense with it. */
static int patch_status(const struct ticket *t, const struct ticket_patch *p,
			enum status *ns)
{
	if (p->status < -1 || p->status >= ST_COUNT)
		return -EINVAL;
	*ns = p->status >= 0 ? (enum status)p->status : t->status;
	if (date_is_set(p->resolved) &&
	    (!status_is_closed(*ns) || !date_valid(p->resolved)))
		return -EINVAL;
	return 0;
}

static void free_text_fields(struct ticket *t)
{
	free(t->summary);
	free(t->epic);
	free(t->assignee);
	free(t->reporter);
}

/* Copy every text field up front so a failure halfway changes nothing. */
static int dup_patched(struct ticket *nt, const struct ticket *t,
		       const struct ticket_patch *p)
{
	int err;

	if (p->summary && !*p->summary)
		return -EINVAL;
	memset(nt, 0, sizeof(*nt));
	err = dup_field(&nt->summary, p->summary ? p->summary : t->summary);
	if (!err)
		err = dup_field(&nt->epic, p->epic ? p->epic : t->epic);
	if (!err)
		err = dup_field(&nt->assignee,
				p->assignee ? p->assignee : t->assignee);
	if (!err)
		err = dup_field(&nt->reporter,
				p->reporter ? p->reporter : t->reporter);
	if (err)
		free_text_fields(nt);
	return err;
}

int ticket_edit(struct store *st, const char *id, const struct ticket_patch *p,
		struct date today)
{
	size_t i = ticket_index(st, id);
	struct ticket *t, nt;
	enum status ns;
	int err;

	if (i == NOT_FOUND)
		return -ENOENT;
	t = vec_at(&st->tickets, i);
	err = patch_status(t, p, &ns);
	if (err)
		return err;
	err = dup_patched(&nt, t, p);
	if (err)
		return err;

	free_text_fields(t);
	t->summary = nt.summary;
	t->epic = nt.epic;
	t->assignee = nt.assignee;
	t->reporter = nt.reporter;
	t->status = ns;
	if (!status_is_closed(ns))
		memset(&t->resolved, 0, sizeof(t->resolved));
	else if (date_is_set(p->resolved))
		t->resolved = p->resolved;
	else if (!date_is_set(t->resolved))
		t->resolved = today;
	t->updated = today;
	return 0;
}

/* ---- queries ------------------------------------------------------------ */

bool ticket_match(const struct ticket *t, const struct ticket_filter *f)
{
	if (f->status >= 0 && t->status != (enum status)f->status)
		return false;
	if (f->epic && !str_ieq(t->epic, f->epic))
		return false;
	if (!f->keyword)
		return true;
	return str_icontains(t->id, f->keyword) ||
	       str_icontains(t->summary, f->keyword) ||
	       str_icontains(t->epic, f->keyword) ||
	       str_icontains(t->assignee, f->keyword) ||
	       str_icontains(t->reporter, f->keyword);
}

static int cmp_ticket_ptr(const void *a, const void *b)
{
	const struct ticket *ta = *(const struct ticket *const *)a;
	const struct ticket *tb = *(const struct ticket *const *)b;

	return ticket_cmp_id(ta->id, tb->id);
}

int ticket_select(const struct store *st, const struct ticket_filter *f,
		  struct vec *out)
{
	size_t i;
	int err;

	for (i = 0; i < st->tickets.len; i++) {
		const struct ticket *t = vec_at(&st->tickets, i);

		if (!ticket_match(t, f))
			continue;
		err = vec_push(out, &t);
		if (err) {
			vec_free(out);
			return err;
		}
	}
	if (out->len)
		qsort(out->data, out->len, out->esz, cmp_ticket_ptr);
	return 0;
}
