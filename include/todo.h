/* SPDX-License-Identifier: MIT */
/*
 * todo.h - TODO items.
 *
 * TODOs have a stable numeric ID that is never reused, so "todo done 7"
 * keeps meaning the same item even after others are deleted.
 */
#ifndef WORKLOG_TODO_H
#define WORKLOG_TODO_H

#include <stdbool.h>
#include <stddef.h>

#include "date.h"
#include "util.h"

struct store;

#define TODO_TEXT_MAX 1024

struct todo {
	unsigned long id;
	char *text;
	struct date due; /* unset if none */
	char *ticket;	 /* linked ticket ID, "" if none */
	bool done;
	struct date created;
};

/**
 * todo_new - build a TODO with freshly copied strings
 * @t: receives the TODO (id 0 until todo_add()); owned by the caller on
 *     success only
 * @text: non-empty description (borrowed)
 * @due: due date, or an unset date
 * @ticket: linked ticket ID or NULL/"" (borrowed); stored upper-cased
 * @today: the creation date
 *
 * Return: 0, -EINVAL, or -ENOMEM.
 */
int todo_new(struct todo *t, const char *text, struct date due,
	     const char *ticket, struct date today);

/** todo_free - release the members of @t (not @t itself). */
void todo_free(struct todo *t);

/**
 * todo_add - append a TODO to the store and give it an ID
 * @st: store
 * @t: the TODO; ownership is ALWAYS taken, even on failure
 * @id: receives the new ID (may be NULL)
 *
 * Return: 0 or -ENOMEM.
 */
int todo_add(struct store *st, struct todo *t, unsigned long *id);

/**
 * todo_find - look a TODO up by ID
 * @st: store (borrowed)
 * @id: TODO ID
 *
 * Return: borrowed pointer valid until the store's TODO list changes,
 * or NULL.
 */
const struct todo *todo_find(const struct store *st, unsigned long id);

/** todo_done - mark done (idempotent).  Return: 0 or -ENOENT. */
int todo_done(struct store *st, unsigned long id);

/** todo_rm - delete a TODO.  Return: 0 or -ENOENT. */
int todo_rm(struct store *st, unsigned long id);

/**
 * todo_carry - move unfinished TODOs from earlier days to @today
 * @st: store
 * @today: the new creation date
 *
 * Why every earlier day and not only yesterday: after a weekend or a
 * holiday the unfinished items would otherwise be stranded.  Running it
 * twice in one day does nothing the second time.
 *
 * Return: how many TODOs were carried over.
 */
size_t todo_carry(struct store *st, struct date today);

/**
 * todo_select - collect TODOs ordered by due date (undated last), then ID
 * @st: store (borrowed)
 * @open_only: skip finished items
 * @out: an initialised vec of "const struct todo *", borrowed from the
 *       store.  Release with vec_free() only.
 *
 * Return: 0 or -ENOMEM.
 */
int todo_select(const struct store *st, bool open_only, struct vec *out);

#endif /* WORKLOG_TODO_H */
