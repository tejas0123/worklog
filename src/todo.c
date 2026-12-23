/* SPDX-License-Identifier: MIT */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "store.h"
#include "ticket.h"
#include "todo.h"

#define NOT_FOUND ((size_t) - 1)

void todo_free(struct todo *t)
{
	free(t->text);
	free(t->ticket);
	memset(t, 0, sizeof(*t));
}

int todo_new(struct todo *t, const char *text, struct date due,
	     const char *ticket, struct date today)
{
	struct todo nt;
	char *p;

	if (!ticket)
		ticket = "";
	if (!text || !*text || strlen(text) > TODO_TEXT_MAX ||
	    !date_valid(today) || (date_is_set(due) && !date_valid(due)) ||
	    (*ticket && !ticket_id_valid(ticket)))
		return -EINVAL;
	memset(&nt, 0, sizeof(nt));
	nt.text = str_dup(text);
	nt.ticket = str_dup(ticket);
	if (!nt.text || !nt.ticket) {
		todo_free(&nt);
		return -ENOMEM;
	}
	for (p = nt.ticket; *p; p++)
		*p = (char)toupper((unsigned char)*p);
	nt.due = due;
	nt.created = today;
	*t = nt;
	return 0;
}

int todo_add(struct store *st, struct todo *t, unsigned long *id)
{
	int err;

	t->id = st->next_todo;
	err = vec_push(&st->todos, t);
	if (err) {
		todo_free(t);
		return err;
	}
	st->next_todo++;
	if (id)
		*id = t->id;
	return 0;
}

static size_t todo_index(const struct store *st, unsigned long id)
{
	size_t i;

	for (i = 0; i < st->todos.len; i++)
		if (((const struct todo *)vec_at(&st->todos, i))->id == id)
			return i;
	return NOT_FOUND;
}

const struct todo *todo_find(const struct store *st, unsigned long id)
{
	size_t i = todo_index(st, id);

	return i == NOT_FOUND ? NULL : vec_at(&st->todos, i);
}

int todo_done(struct store *st, unsigned long id)
{
	size_t i = todo_index(st, id);

	if (i == NOT_FOUND)
		return -ENOENT;
	((struct todo *)vec_at(&st->todos, i))->done = true;
	return 0;
}

int todo_rm(struct store *st, unsigned long id)
{
	size_t i = todo_index(st, id);

	if (i == NOT_FOUND)
		return -ENOENT;
	todo_free(vec_at(&st->todos, i));
	vec_remove(&st->todos, i);
	return 0;
}

size_t todo_carry(struct store *st, struct date today)
{
	size_t i, n = 0;

	for (i = 0; i < st->todos.len; i++) {
		struct todo *t = vec_at(&st->todos, i);

		if (t->done || date_cmp(t->created, today) >= 0)
			continue;
		t->created = today;
		n++;
	}
	return n;
}

/* Dated items first, soonest first; then creation order via the ID. */
static int cmp_todo_ptr(const void *a, const void *b)
{
	const struct todo *ta = *(const struct todo *const *)a;
	const struct todo *tb = *(const struct todo *const *)b;
	bool sa = date_is_set(ta->due), sb = date_is_set(tb->due);

	if (sa != sb)
		return sa ? -1 : 1;
	if (sa && date_cmp(ta->due, tb->due))
		return date_cmp(ta->due, tb->due);
	return (ta->id > tb->id) - (ta->id < tb->id);
}

int todo_select(const struct store *st, bool open_only, struct vec *out)
{
	size_t i;
	int err;

	for (i = 0; i < st->todos.len; i++) {
		const struct todo *t = vec_at(&st->todos, i);

		if (open_only && t->done)
			continue;
		err = vec_push(out, &t);
		if (err) {
			vec_free(out);
			return err;
		}
	}
	if (out->len)
		qsort(out->data, out->len, out->esz, cmp_todo_ptr);
	return 0;
}
