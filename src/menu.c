/* SPDX-License-Identifier: MIT */
/*
 * menu.c - the interactive menu.
 *
 * It only asks questions.  The answers are turned into an ordinary
 * command line and handed to cli_run(), so validation and error messages
 * are exactly those of the non-interactive commands.
 */
#include <stdlib.h>
#include <string.h>

#include "cli.h"

#define MENU_MAX_ARGS	 40
#define MENU_MAX_TICKETS 8

/* A command line under construction. */
struct cmdline {
	const char *argv[MENU_MAX_ARGS];
	int argc;
};

static void cl_add(struct cmdline *cl, const char *arg)
{
	if (cl->argc < MENU_MAX_ARGS)
		cl->argv[cl->argc++] = arg;
}

/* Add "--name value" only if the user typed something. */
static void cl_opt(struct cmdline *cl, const char *name, const char *value)
{
	if (*value) {
		cl_add(cl, name);
		cl_add(cl, value);
	}
}

/* Failures were already reported by the command; the menu carries on. */
static void cl_run(struct cli *c, struct cmdline *cl)
{
	cli_run(c, cl->argc, (char **)cl->argv);
	fputc('\n', stdout);
}

/**
 * ask - prompt for one line
 * @sb: scratch buffer that will hold the answer
 * @label: prompt text
 *
 * Return: the trimmed answer (inside @sb), or NULL at end of input.
 */
static const char *ask(struct sb *sb, const char *label)
{
	fputs(label, stdout);
	fflush(stdout);
	if (sb_getline(sb, stdin) <= 0)
		return NULL;
	if (!sb->buf && sb_adds(sb, ""))
		return NULL;
	return str_trim(sb->buf);
}

/* Split "A-1, B-2 C-3" in place at commas and blanks. */
static size_t split_words(char *s, const char **out, size_t max)
{
	bool in_word = false;
	size_t n = 0;

	for (; *s; s++) {
		if (*s == ',' || *s == ' ' || *s == '\t') {
			*s = '\0';
			in_word = false;
		} else if (!in_word) {
			in_word = true;
			if (n < max)
				out[n++] = s;
		}
	}
	return n;
}

/* ---- the menu items ----------------------------------------------------------- */

static int item_log(struct cli *c)
{
	struct sb text, mood, note, ids;
	const char *words[MENU_MAX_TICKETS];
	struct cmdline cl = { { "log", "add" }, 2 };
	size_t i, n = 0;
	int more = 0;

	sb_init(&text);
	sb_init(&mood);
	sb_init(&note);
	sb_init(&ids);
	if (ask(&text, "What did you do? ") && ask(&mood, "Mood 1-5 [3]: ") &&
	    ask(&note, "Achievement note (blank if none): ") &&
	    ask(&ids, "Ticket IDs (blank if none): ")) {
		more = 1;
		if (*sb_str(&text)) {
			cl_opt(&cl, "--mood", sb_str(&mood));
			cl_opt(&cl, "--achievement", sb_str(&note));
			n = split_words(ids.buf, words, MENU_MAX_TICKETS);
			for (i = 0; i < n; i++)
				cl_opt(&cl, "--ticket", words[i]);
			cl_add(&cl, "--");
			cl_add(&cl, sb_str(&text));
			cl_run(c, &cl);
		}
	}
	sb_free(&text);
	sb_free(&mood);
	sb_free(&note);
	sb_free(&ids);
	return more;
}

static int item_ticket_add(struct cli *c)
{
	struct sb id, sum, epic, status;
	struct cmdline cl = { { "ticket", "add" }, 2 };
	int more = 0;

	sb_init(&id);
	sb_init(&sum);
	sb_init(&epic);
	sb_init(&status);
	if (ask(&id, "Ticket ID (e.g. ISW-123): ") && ask(&sum, "Summary: ") &&
	    ask(&epic, "Epic (blank if none): ") &&
	    ask(&status, "Status [open]: ")) {
		more = 1;
		cl_opt(&cl, "--epic", sb_str(&epic));
		cl_opt(&cl, "--status", sb_str(&status));
		cl_add(&cl, "--");
		cl_add(&cl, sb_str(&id));
		cl_add(&cl, sb_str(&sum));
		cl_run(c, &cl);
	}
	sb_free(&id);
	sb_free(&sum);
	sb_free(&epic);
	sb_free(&status);
	return more;
}

static int item_ticket_ls(struct cli *c)
{
	struct sb word, status;
	struct cmdline cl = { { "ticket", "ls" }, 2 };
	int more = 0;

	sb_init(&word);
	sb_init(&status);
	if (ask(&word, "Search word (blank for all): ") &&
	    ask(&status, "Only status (blank for all): ")) {
		more = 1;
		cl_opt(&cl, "--search", sb_str(&word));
		cl_opt(&cl, "--status", sb_str(&status));
		cl_run(c, &cl);
	}
	sb_free(&word);
	sb_free(&status);
	return more;
}

/* Ask one question, then run "<fixed words...> [--] <answer>". */
static int item_ask_one(struct cli *c, const char *prompt, const char *a,
			const char *b)
{
	struct sb answer;
	struct cmdline cl = { { 0 }, 0 };
	int more = 0;

	sb_init(&answer);
	if (ask(&answer, prompt)) {
		more = 1;
		cl_add(&cl, a);
		cl_add(&cl, b);
		cl_add(&cl, sb_str(&answer));
		cl_run(c, &cl);
	}
	sb_free(&answer);
	return more;
}

static int item_todo_add(struct cli *c)
{
	struct sb text, due, ticket;
	struct cmdline cl = { { "todo", "add" }, 2 };
	int more = 0;

	sb_init(&text);
	sb_init(&due);
	sb_init(&ticket);
	if (ask(&text, "TODO: ") &&
	    ask(&due, "Due date YYYY-MM-DD (blank): ") &&
	    ask(&ticket, "Ticket ID (blank): ")) {
		more = 1;
		cl_opt(&cl, "--due", sb_str(&due));
		cl_opt(&cl, "--ticket", sb_str(&ticket));
		cl_add(&cl, "--");
		cl_add(&cl, sb_str(&text));
		cl_run(c, &cl);
	}
	sb_free(&text);
	sb_free(&due);
	sb_free(&ticket);
	return more;
}

/* Run a fixed command line such as { "view" }. */
static int item_fixed(struct cli *c, const char *a, const char *b)
{
	struct cmdline cl = { { 0 }, 0 };

	cl_add(&cl, a);
	if (b)
		cl_add(&cl, b);
	cl_run(c, &cl);
	return 1;
}

static void print_menu(const struct cli *c)
{
	printf("worklog - interactive menu (data file: %s)\n\n"
	       "  1) Log today's work\n"
	       "  2) Add a ticket\n"
	       "  3) List tickets\n"
	       "  4) Show a ticket\n"
	       "  5) Add a TODO\n"
	       "  6) List open TODOs\n"
	       "  7) Mark a TODO done\n"
	       "  8) Carry unfinished TODOs over to today\n"
	       "  9) View today\n"
	       "  w) View this week\n"
	       "  s) Summary\n"
	       "  q) Quit\n\n",
	       c->path);
}

/* Returns 0 to leave the menu. */
static int choose(struct cli *c, char key)
{
	switch (key) {
	case '1':
		return item_log(c);
	case '2':
		return item_ticket_add(c);
	case '3':
		return item_ticket_ls(c);
	case '4':
		return item_ask_one(c, "Ticket ID: ", "ticket", "show");
	case '5':
		return item_todo_add(c);
	case '6':
		return item_fixed(c, "todo", "ls");
	case '7':
		return item_ask_one(c, "TODO number: ", "todo", "done");
	case '8':
		return item_fixed(c, "todo", "carry");
	case '9':
		return item_fixed(c, "view", NULL);
	case 'w':
		return item_fixed(c, "view", "--week");
	case 's':
		return item_fixed(c, "summary", NULL);
	case 'q':
		return 0;
	default:
		puts("Please choose one of the listed keys.\n");
		return 1;
	}
}

int menu_run(struct cli *c)
{
	struct sb line;
	const char *choice;
	int more = 1;

	sb_init(&line);
	while (more) {
		print_menu(c);
		choice = ask(&line, "> ");
		if (!choice) {
			fputc('\n', stdout);
			break;
		}
		more = choice[0] && !choice[1] ? choose(c, choice[0]) :
						 choose(c, '?');
		if (!more)
			break;
	}
	sb_free(&line);
	return 0;
}
