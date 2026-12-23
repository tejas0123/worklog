/* SPDX-License-Identifier: MIT */
/*
 * ticket.h - tickets (Jira issues) and their operations on a store.
 *
 * All string members of struct ticket are owned, never NULL ("" means
 * "not set") and are released by ticket_free().
 */
#ifndef WORKLOG_TICKET_H
#define WORKLOG_TICKET_H

#include <stdbool.h>
#include <stddef.h>

#include "date.h"
#include "util.h"

struct store;

#define TICKET_ID_MAX	 32
#define TICKET_FIELD_MAX 255

enum status {
	ST_OPEN,
	ST_PROGRESS,
	ST_DONE,
	ST_CANCELED,
	ST_COUNT,
};

struct ticket {
	char *id;
	char *summary;
	char *epic;
	char *assignee;
	char *reporter;
	enum status status;
	struct date created;
	struct date updated;
	struct date resolved; /* unset unless done or canceled */
};

/** Fields that ticket_edit() may change; NULL / -1 / unset mean "keep". */
struct ticket_patch {
	const char *summary;
	const char *epic;
	const char *assignee;
	const char *reporter;
	int status;	      /* an enum status, or -1 to keep */
	struct date resolved; /* unset: set automatically from the status */
};

/** Selection criteria for ticket_select(); unset members match anything. */
struct ticket_filter {
	int status;	     /* an enum status, or -1 for any */
	const char *epic;    /* case-insensitive exact match */
	const char *keyword; /* case-insensitive, in id/summary/epic/people */
};

/** status_name - display name: "Open", "In Progress", "Done", "Canceled". */
const char *status_name(enum status s);

/** status_token - lowercase token used in the data file and on the CLI. */
const char *status_token(enum status s);

/**
 * status_parse - strict parse of one of the four statuses
 * @s: "open", "in-progress", "In Progress", "DONE", ... (borrowed)
 * @out: receives the status
 *
 * Return: 0 or -EINVAL.
 */
int status_parse(const char *s, enum status *out);

/**
 * status_from_text - lenient mapping of foreign status names (Jira)
 * @s: any status text, e.g. "In Review", "Closed", "Won't Do" (borrowed)
 *
 * Return: the closest status; unknown text maps to ST_OPEN.
 */
enum status status_from_text(const char *s);

/** status_is_closed - true for ST_DONE and ST_CANCELED. */
bool status_is_closed(enum status s);

/** ticket_id_valid - true for IDs like ISW-95080 (at most 32 bytes). */
bool ticket_id_valid(const char *id);

/**
 * ticket_new - build a ticket with freshly copied strings
 * @t: receives the ticket; owned by the caller on success only
 * @id: ticket ID, stored upper-cased (borrowed)
 * @summary: required, non-empty (borrowed)
 * @epic: may be NULL or "" (borrowed)
 * @assignee: may be NULL or "" (borrowed)
 * @reporter: may be NULL or "" (borrowed)
 * @status: initial status
 * @today: sets created and updated; also resolved if @status is closed
 *
 * Return: 0, -EINVAL for an invalid ID or over-long/empty field, -ENOMEM.
 */
int ticket_new(struct ticket *t, const char *id, const char *summary,
	       const char *epic, const char *assignee, const char *reporter,
	       enum status status, struct date today);

/** ticket_free - release the strings of @t (not @t itself). */
void ticket_free(struct ticket *t);

/**
 * ticket_add - put a ticket into the store
 * @st: store
 * @t: the ticket; ownership is ALWAYS taken, even on failure, so callers
 *     have a single cleanup rule and never leak on an error path
 *
 * Return: 0, -EEXIST if the ID is already used, or -ENOMEM.
 */
int ticket_add(struct store *st, struct ticket *t);

/**
 * ticket_put - add a ticket, or replace the one with the same ID
 * @st: store
 * @t: the ticket; ownership is ALWAYS taken, even on failure
 * @replaced: set to true if an existing ticket was overwritten (may be NULL)
 *
 * Why: re-importing a newer Jira export should refresh tickets, not fail.
 * Replacing never allocates, so it cannot fail halfway.
 *
 * Return: 0 or -ENOMEM.
 */
int ticket_put(struct store *st, struct ticket *t, bool *replaced);

/**
 * ticket_find - look a ticket up by ID, ignoring case
 * @st: store (borrowed)
 * @id: ticket ID (borrowed)
 *
 * Return: borrowed pointer, valid until the next change to the store's
 * ticket list; NULL if there is no such ticket.
 */
const struct ticket *ticket_find(const struct store *st, const char *id);

/**
 * ticket_edit - change fields of a ticket
 * @st: store
 * @id: ticket to change (borrowed)
 * @p: changes to apply (borrowed); the ticket is untouched on any error
 * @today: becomes the "updated" date, and "resolved" on closing
 *
 * Closing a ticket sets resolved (unless @p->resolved says otherwise);
 * reopening clears it.
 *
 * Return: 0, -ENOENT, -EINVAL (bad field, or resolved date on an open
 * ticket), or -ENOMEM.
 */
int ticket_edit(struct store *st, const char *id, const struct ticket_patch *p,
		struct date today);

/**
 * ticket_rm - delete a ticket
 * @st: store
 * @id: ticket to delete (borrowed)
 *
 * Log entries and TODOs that mention the ID keep it as plain text.
 *
 * Return: 0 or -ENOENT.
 */
int ticket_rm(struct store *st, const char *id);

/** ticket_match - true if @t satisfies every criterion of @f. */
bool ticket_match(const struct ticket *t, const struct ticket_filter *f);

/**
 * ticket_select - collect matching tickets, sorted by ID
 * @st: store (borrowed)
 * @f: criteria (borrowed)
 * @out: an initialised vec of "const struct ticket *"; the elements are
 *       borrowed from the store.  Release with vec_free() only.
 *
 * Return: 0 or -ENOMEM.
 */
int ticket_select(const struct store *st, const struct ticket_filter *f,
		  struct vec *out);

/** ticket_cmp_id - order IDs by project prefix, then by number. */
int ticket_cmp_id(const char *a, const char *b);

#endif /* WORKLOG_TICKET_H */
