/* SPDX-License-Identifier: MIT */
#include <stdlib.h>
#include <string.h>

#include "store.h"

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
