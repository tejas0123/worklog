/* SPDX-License-Identifier: MIT */
/*
 * cli.h - command-line framework shared by cli.c, commands.c and menu.c.
 *
 * Commands are described by a table of struct cmd.  Groups ("ticket")
 * have sub-commands, leaves have a handler.  Handlers print their own
 * error messages and return 0 or a negative errno; only cli_main() turns
 * that into a process exit status.
 */
#ifndef WORKLOG_CLI_H
#define WORKLOG_CLI_H

#include "report.h"
#include "store.h"

#define WORKLOG_VERSION "1.0.0"
#define DEFAULT_FILE	"worklog.dat"
#define ENV_FILE	"WORKLOG_FILE"

/* Exit statuses; see cli_exit_code(). */
#define EXIT_OK	      0
#define EXIT_FAIL     1
#define EXIT_USAGE    2
#define EXIT_NOTFOUND 3
#define EXIT_CORRUPT  4
#define EXIT_NOMEM    5
#define EXIT_EXISTS   6

struct cli {
	struct store st;
	struct out out; /* where reports go (stdout) */
	struct date today;
	const char *path; /* the data file in use (borrowed) */
	bool loaded;	  /* st holds the file's content */
};

struct cmd {
	const char *name;
	const char *usage;   /* what follows "worklog " in the usage line */
	const char *help;    /* one-line description */
	const char *options; /* option descriptions, or NULL */
	int (*fn)(struct cli *c, const struct cmd *self, int argc, char **argv);
	const struct cmd *sub; /* sub-commands of a group, else NULL */
	size_t nsub;
};

/* ---- option parsing -------------------------------------------------------- */

#define ARGS_MAX_OPTS 8
#define ARGS_MAX_POS  16

struct optspec {
	const char *name; /* long name without the dashes */
	bool takes_arg;
	bool repeatable; /* every value is also kept in args.rep */
};

/*
 * Result of parsing one command line.  opt[i] belongs to spec[i]: NULL if
 * the option was absent, its value (or "" for a flag) if present.
 */
struct args {
	const char *opt[ARGS_MAX_OPTS];
	const char *pos[ARGS_MAX_POS];
	size_t npos;
	struct vec rep; /* values of the repeatable option, in order */
	bool help;	/* --help was seen and has been printed */
};

/**
 * args_parse - parse options and positional arguments
 * @self: the command (for messages)
 * @argc: number of arguments after the command name
 * @argv: the arguments (borrowed; @a points into them)
 * @spec: accepted options
 * @nspec: number of options, at most ARGS_MAX_OPTS
 * @min_pos: fewest positional arguments allowed
 * @max_pos: most positional arguments allowed, at most ARGS_MAX_POS
 * @a: receives the result; always initialised, so args_free() is safe
 *     afterwards whatever the return value
 *
 * Accepts "--name value", "--name=value", "-h/--help" and "--" to end
 * options; a lone "-" is a positional argument (stdin/stdout).  With
 * --help the help is printed, @a->help set and 0 returned.
 *
 * Return: 0, -EINVAL after printing a usage error, or -ENOMEM.
 */
int args_parse(const struct cmd *self, int argc, char **argv,
	       const struct optspec *spec, size_t nspec, size_t min_pos,
	       size_t max_pos, struct args *a);

/** args_free - release what args_parse() allocated. */
void args_free(struct args *a);

/* ---- helpers for handlers ----------------------------------------------------- */

/**
 * cli_err - print "worklog: <message>" to stderr
 * @err: negative errno to hand back
 * @fmt: printf-style message
 *
 * Return: @err, so handlers can write "return cli_err(-ENOENT, ...)".
 */
int cli_err(int err, const char *fmt, ...) PRINTF_LIKE(2, 3);

/** usage_err - like cli_err(-EINVAL) plus the command's usage line. */
int usage_err(const struct cmd *self, const char *fmt, ...) PRINTF_LIKE(2, 3);

/** cli_help - print the help of @self to stdout.  Return: 0. */
int cli_help(const struct cmd *self);

/**
 * cli_load - read the data file once; a missing file is an empty log
 * @c: context
 *
 * Return: 0, or a negative errno after printing why.
 */
int cli_load(struct cli *c);

/** cli_save - write the data file after a change.  Return: 0 or -errno. */
int cli_save(struct cli *c);

/** arg_date - parse a YYYY-MM-DD option value, printing an error if bad. */
int arg_date(const struct cmd *self, const char *what, const char *s,
	     struct date *out);

/**
 * cli_set_streams - redirect help and error text (for tests)
 * @out: destination of help text; NULL restores stdout
 * @err: destination of error messages; NULL restores stderr
 */
void cli_set_streams(FILE *out, FILE *err);

/** cli_err_stream - where error messages currently go. */
FILE *cli_err_stream(void);

/** cli_exit_code - map a negative errno to a process exit status. */
int cli_exit_code(int err);

/**
 * cli_run - run one command line (without the program name)
 * @c: context
 * @argc: number of arguments
 * @argv: arguments such as { "ticket", "ls", "--status", "open" }
 *
 * Return: 0 or a negative errno; messages were already printed.
 */
int cli_run(struct cli *c, int argc, char **argv);

/** cli_main - the whole program.  Return: the process exit status. */
int cli_main(int argc, char **argv);

/** The top-level command table (defined in commands.c). */
extern const struct cmd cli_root;

/**
 * menu_run - the interactive menu used when no arguments are given
 * @c: context
 *
 * Every menu item gathers its input and then calls cli_run(), so the menu
 * and the command line share one implementation and one set of checks.
 *
 * Return: 0 when the user quits (or stdin ends).
 */
int menu_run(struct cli *c);

#endif /* WORKLOG_CLI_H */
