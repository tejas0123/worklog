/* SPDX-License-Identifier: MIT */
/*
 * store.h - the whole database, held in memory and saved as one text file.
 */
#ifndef WORKLOG_STORE_H
#define WORKLOG_STORE_H

#include "ticket.h"
#include "todo.h"
#include "util.h"
#include "worklog.h"

struct store {
	char *path; /* data file, owned; NULL for a purely in-memory store */
	struct vec tickets;	 /* struct ticket */
	struct vec entries;	 /* struct entry */
	struct vec todos;	 /* struct todo */
	unsigned long next_todo; /* ID for the next TODO */
	char errmsg[160];	 /* why the last store_load() failed */
};

/** store_init - make an empty store (does not allocate). */
void store_init(struct store *st);

/** store_clear - drop all records but keep the path. */
void store_clear(struct store *st);

/** store_free - release everything, including the path. */
void store_free(struct store *st);

#endif /* WORKLOG_STORE_H */
