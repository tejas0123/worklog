/* SPDX-License-Identifier: MIT */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "store.h"
#include "ticket.h"
#include "worklog.h"

void entry_free(struct entry *e)
{
	free(e->note);
	free(e->text);
	vec_free_strs(&e->tickets);
	memset(e, 0, sizeof(*e));
}

static bool has_ticket(const struct vec *v, const char *id)
{
	size_t i;

	for (i = 0; i < v->len; i++)
		if (str_ieq(*(char **)vec_at(v, i), id))
			return true;
	return false;
}

/* Store one more upper-cased link unless it is already there. */
static int link_ticket(struct vec *v, const char *id)
{
	char *copy, *p;
	int err;

	if (!ticket_id_valid(id))
		return -EINVAL;
	if (has_ticket(v, id))
		return 0;
	copy = str_dup(id);
	if (!copy)
		return -ENOMEM;
	for (p = copy; *p; p++)
		*p = (char)toupper((unsigned char)*p);
	err = vec_push(v, &copy);
	if (err)
		free(copy);
	return err;
}

static int check_args(struct date date, int mood, const char *achievement,
		      const char *text)
{
	if (!date_valid(date) || mood < MOOD_MIN || mood > MOOD_MAX)
		return -EINVAL;
	if (!text || !*text || strlen(text) > ENTRY_TEXT_MAX)
		return -EINVAL;
	if (achievement &&
	    (!*achievement || strlen(achievement) > ENTRY_TEXT_MAX))
		return -EINVAL;
	return 0;
}

int entry_new(struct entry *e, struct date date, int mood,
	      const char *achievement, const char *text,
	      const char *const *tickets, size_t nt)
{
	struct entry ne;
	size_t i;
	int err = check_args(date, mood, achievement, text);

	if (err)
		return err;
	memset(&ne, 0, sizeof(ne));
	vec_init(&ne.tickets, sizeof(char *));
	ne.date = date;
	ne.mood = mood;
	ne.achievement = achievement != NULL;
	ne.note = str_dup(achievement ? achievement : "");
	ne.text = str_dup(text);
	if (!ne.note || !ne.text) {
		entry_free(&ne);
		return -ENOMEM;
	}
	for (i = 0; i < nt && !err; i++)
		err = link_ticket(&ne.tickets, tickets[i]);
	if (err) {
		entry_free(&ne);
		return err;
	}
	*e = ne;
	return 0;
}

int entry_add(struct store *st, struct entry *e)
{
	int err = vec_push(&st->entries, e);

	if (err)
		entry_free(e);
	return err;
}

int entry_rm(struct store *st, size_t index)
{
	if (index >= st->entries.len)
		return -ENOENT;
	entry_free(vec_at(&st->entries, index));
	vec_remove(&st->entries, index);
	return 0;
}

size_t entry_index(const struct store *st, const struct entry *e)
{
	return (size_t)(e - (const struct entry *)st->entries.data);
}

bool entry_links(const struct entry *e, const char *id)
{
	return has_ticket(&e->tickets, id);
}

/* Date first; equal dates keep the order in which they were logged. The
 * pointer comparison is well defined: both point into the same array. */
static int cmp_entry_ptr(const void *a, const void *b)
{
	const struct entry *ea = *(const struct entry *const *)a;
	const struct entry *eb = *(const struct entry *const *)b;
	int d = date_cmp(ea->date, eb->date);

	return d ? d : (ea > eb) - (ea < eb);
}

int entry_select(const struct store *st, struct date from, struct date to,
		 struct vec *out)
{
	size_t i;
	int err;

	for (i = 0; i < st->entries.len; i++) {
		const struct entry *e = vec_at(&st->entries, i);

		if (date_cmp(e->date, from) < 0 || date_cmp(e->date, to) > 0)
			continue;
		err = vec_push(out, &e);
		if (err) {
			vec_free(out);
			return err;
		}
	}
	if (out->len)
		qsort(out->data, out->len, out->esz, cmp_entry_ptr);
	return 0;
}
