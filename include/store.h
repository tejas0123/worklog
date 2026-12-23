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

/**
 * store_load - read the data file into an empty store
 * @st: store; any previous content is dropped and @st->path is set
 * @path: data file (borrowed)
 *
 * A missing file is reported as -ENOENT and leaves a valid empty store,
 * so callers can treat "first run" as success.  Tolerates CRLF line
 * endings and a UTF-8 byte order mark.
 *
 * Return: 0; -ENOENT; -EBADMSG if the file is corrupt (st->errmsg says
 * where and why); -EIO; -ENOMEM.  The store is empty on any error.
 */
int store_load(struct store *st, const char *path);

/**
 * store_save - write the store to st->path atomically
 * @st: store (borrowed)
 *
 * Writes "<path>.tmp", syncs it, copies the previous file to "<path>.bak"
 * and renames the temporary file into place, so a crash or full disk
 * never leaves a half-written data file.
 *
 * Return: 0 or a negative errno value.
 */
int store_save(const struct store *st);

/** store_free - release everything, including the path. */
void store_free(struct store *st);

#endif /* WORKLOG_STORE_H */
