/* SPDX-License-Identifier: MIT */
/*
 * worklog.h - daily log entries.
 *
 * Several entries may share a date.  An entry has no ID of its own: it is
 * addressed by its position in the store, which entry_index() reports.
 */
#ifndef WORKLOG_WORKLOG_H
#define WORKLOG_WORKLOG_H

#include <stdbool.h>
#include <stddef.h>

#include "date.h"
#include "util.h"

struct store;

#define MOOD_MIN       1
#define MOOD_MAX       5
#define ENTRY_TEXT_MAX 65536

struct entry {
	struct date date;
	int mood; /* MOOD_MIN..MOOD_MAX */
	bool achievement;
	char *note;	    /* achievement description, "" if none */
	char *text;	    /* the free-text log */
	struct vec tickets; /* owned char *: linked ticket IDs */
};

/**
 * entry_new - build an entry with freshly copied strings
 * @e: receives the entry; owned by the caller on success only
 * @date: valid date
 * @mood: MOOD_MIN..MOOD_MAX
 * @achievement: NULL for an ordinary entry, otherwise the achievement note
 *               (non-empty); also sets the achievement flag
 * @text: log text, non-empty (borrowed)
 * @tickets: array of ticket IDs, stored upper-cased (borrowed)
 * @nt: number of IDs; duplicates are dropped
 *
 * Return: 0, -EINVAL, or -ENOMEM.
 */
int entry_new(struct entry *e, struct date date, int mood,
	      const char *achievement, const char *text,
	      const char *const *tickets, size_t nt);

/** entry_free - release the members of @e (not @e itself). */
void entry_free(struct entry *e);

/**
 * entry_add - append an entry to the store
 * @st: store
 * @e: the entry; ownership is ALWAYS taken, even on failure
 *
 * Return: 0 or -ENOMEM.
 */
int entry_add(struct store *st, struct entry *e);

/**
 * entry_rm - delete the entry at position @index
 * @st: store
 * @index: zero-based position as given by entry_index()
 *
 * Return: 0 or -ENOENT.
 */
int entry_rm(struct store *st, size_t index);

/** entry_index - position of @e, which must belong to @st. */
size_t entry_index(const struct store *st, const struct entry *e);

/**
 * entry_select - collect the entries dated within [@from, @to]
 * @st: store (borrowed)
 * @from: first day, inclusive
 * @to: last day, inclusive
 * @out: an initialised vec of "const struct entry *", borrowed from the
 *       store and ordered by date, then by position.  vec_free() only.
 *
 * Return: 0 or -ENOMEM.
 */
int entry_select(const struct store *st, struct date from, struct date to,
		 struct vec *out);

/** entry_links - true if @e links ticket @id (case-insensitive). */
bool entry_links(const struct entry *e, const char *id);

#endif /* WORKLOG_WORKLOG_H */
