/* SPDX-License-Identifier: MIT */
/*
 * cli.c - option parsing, help, error reporting, dispatch and main().
 */
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "cli.h"
#include "platform.h"

/* ---- messages --------------------------------------------------------------- */

static FILE *out_fp;
static FILE *err_fp;

void cli_set_streams(FILE *out, FILE *err)
{
	out_fp = out;
	err_fp = err;
}

FILE *cli_err_stream(void)
{
	return err_fp ? err_fp : stderr;
}

static FILE *help_stream(void)
{
	return out_fp ? out_fp : stdout;
}

static void vmsg(const char *fmt, va_list ap)
{
	fputs("worklog: ", cli_err_stream());
	vfprintf(cli_err_stream(), fmt, ap);
	fputc('\n', cli_err_stream());
}

int cli_err(int err, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vmsg(fmt, ap);
	va_end(ap);
	return err;
}

int usage_err(const struct cmd *self, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vmsg(fmt, ap);
	va_end(ap);
	fprintf(cli_err_stream(),
		"usage: worklog %s\nTry '--help' for details.\n", self->usage);
	return -EINVAL;
}

int cli_exit_code(int err)
{
	switch (err) {
	case 0:
		return EXIT_OK;
	case -EINVAL:
	case -ERANGE:
		return EXIT_USAGE;
	case -ENOENT:
		return EXIT_NOTFOUND;
	case -EBADMSG:
		return EXIT_CORRUPT;
	case -ENOMEM:
		return EXIT_NOMEM;
	case -EEXIST:
		return EXIT_EXISTS;
	default:
		return EXIT_FAIL;
	}
}

/* ---- help ------------------------------------------------------------------- */

int cli_help(const struct cmd *self)
{
	size_t i;

	FILE *fp = help_stream();

	fprintf(fp, "Usage: worklog %s\n\n%s\n", self->usage, self->help);
	if (self->sub) {
		fputs("\nCommands:\n", fp);
		for (i = 0; i < self->nsub; i++)
			fprintf(fp, "  %-9s %s\n", self->sub[i].name,
				self->sub[i].help);
		fputs("\nRun a command with --help for its options.\n", fp);
	}
	if (self->options)
		fprintf(fp, "\n%s\n", self->options);
	return 0;
}

/* ---- option parsing --------------------------------------------------------- */

void args_free(struct args *a)
{
	vec_free(&a->rep);
}

/* Find the spec for "--name[=value]"; returns its index or -1. */
static int find_option(const struct optspec *spec, size_t n, const char *name,
		       size_t len)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (strlen(spec[i].name) == len &&
		    strncmp(spec[i].name, name, len) == 0)
			return (int)i;
	return -1;
}

/* Handle one "--name[=value]" argument at argv[*i]. */
static int parse_long_option(const struct cmd *self, struct args *a,
			     const struct optspec *spec, size_t nspec, int argc,
			     char **argv, int *i)
{
	const char *arg = argv[*i], *name = arg + 2;
	const char *eq = strchr(name, '=');
	const char *val = eq ? eq + 1 : NULL;
	int k = find_option(spec, nspec, name,
			    eq ? (size_t)(eq - name) : strlen(name));

	if (k < 0)
		return usage_err(self, "unknown option '%s'", arg);
	if (!spec[k].takes_arg) {
		if (val)
			return usage_err(self, "option '--%s' takes no value",
					 spec[k].name);
		val = "";
	} else if (!val) {
		if (*i + 1 >= argc)
			return usage_err(self, "option '--%s' needs a value",
					 spec[k].name);
		val = argv[++*i];
	}
	a->opt[k] = val;
	if (spec[k].repeatable && vec_push(&a->rep, &val))
		return -ENOMEM;
	return 0;
}

int args_parse(const struct cmd *self, int argc, char **argv,
	       const struct optspec *spec, size_t nspec, size_t min_pos,
	       size_t max_pos, struct args *a)
{
	bool options_done = false;
	int i, err;

	memset(a, 0, sizeof(*a));
	vec_init(&a->rep, sizeof(const char *));
	for (i = 0; i < argc; i++) {
		const char *arg = argv[i];

		if (options_done || arg[0] != '-' || !arg[1]) {
			if (a->npos == max_pos)
				return usage_err(
					self, "unexpected argument '%s'", arg);
			a->pos[a->npos++] = arg;
		} else if (strcmp(arg, "--") == 0) {
			options_done = true;
		} else if (strcmp(arg, "-h") == 0 ||
			   strcmp(arg, "--help") == 0) {
			a->help = true;
			return cli_help(self);
		} else if (arg[1] != '-') {
			return usage_err(self, "unknown option '%s'", arg);
		} else {
			err = parse_long_option(self, a, spec, nspec, argc,
						argv, &i);
			if (err)
				return err;
		}
	}
	if (a->npos < min_pos)
		return usage_err(self, "missing argument%s",
				 min_pos - a->npos > 1 ? "s" : "");
	return 0;
}

int arg_date(const struct cmd *self, const char *what, const char *s,
	     struct date *out)
{
	if (date_parse(s, out))
		return usage_err(self,
				 "invalid %s '%s' (expected a real date as "
				 "YYYY-MM-DD)",
				 what, s);
	return 0;
}

/* ---- loading and saving ------------------------------------------------------ */

int cli_load(struct cli *c)
{
	int err;

	if (c->loaded)
		return 0;
	err = store_load(&c->st, c->path);
	if (err == -ENOENT) {
		err = 0; /* first run: start with an empty log */
	} else if (err == -EBADMSG) {
		cli_err(err, "cannot read '%s': %s", c->path, c->st.errmsg);
		fprintf(cli_err_stream(),
			"Fix that line by hand, or restore '%s.bak'.\n",
			c->path);
	} else if (err) {
		cli_err(err, "cannot read '%s': %s", c->path, strerror(-err));
	}
	c->loaded = err == 0;
	return err;
}

int cli_save(struct cli *c)
{
	int err = store_save(&c->st);

	if (err)
		cli_err(err, "cannot save '%s': %s", c->path, strerror(-err));
	return err;
}

/* ---- dispatch ---------------------------------------------------------------- */

static const struct cmd *find_sub(const struct cmd *group, const char *name)
{
	size_t i;

	for (i = 0; i < group->nsub; i++)
		if (strcmp(group->sub[i].name, name) == 0)
			return &group->sub[i];
	return NULL;
}

static int dispatch(struct cli *c, const struct cmd *self, int argc,
		    char **argv)
{
	const struct cmd *sub;

	if (!self->sub)
		return self->fn(c, self, argc, argv);
	if (argc == 0)
		return usage_err(self, "a command is required");
	if (strcmp(argv[0], "-h") == 0 || strcmp(argv[0], "--help") == 0 ||
	    strcmp(argv[0], "help") == 0)
		return cli_help(self);
	sub = find_sub(self, argv[0]);
	if (!sub)
		return usage_err(self, "unknown command '%s'", argv[0]);
	return dispatch(c, sub, argc - 1, argv + 1);
}

int cli_run(struct cli *c, int argc, char **argv)
{
	return dispatch(c, &cli_root, argc, argv);
}

/* ---- main --------------------------------------------------------------------- */

/* Which file? --file beats $WORKLOG_FILE beats ./worklog.dat. */
static const char *pick_path(const char *flag)
{
	const char *env = getenv(ENV_FILE);

	if (flag)
		return flag;
	return env && *env ? env : DEFAULT_FILE;
}

static bool want_color(bool no_color_flag)
{
	const char *no_color = getenv("NO_COLOR");

	if (no_color_flag || (no_color && *no_color))
		return false;
	return platform_stdout_color();
}

struct globals {
	const char *file;
	const char *today;
	bool no_color;
};

/* If argv[*i] is "--name" or "--name=value", store the value (consuming
 * the next argument for the first form).  Returns 1 on a match, 0 if it
 * is some other option and -1 if the value is missing. */
static int take_value(const char *name, int argc, char **argv, int *i,
		      const char **val)
{
	size_t n = strlen(name);
	const char *a = argv[*i];

	if (strncmp(a, name, n) != 0)
		return 0;
	if (a[n] == '=') {
		*val = a + n + 1;
		return 1;
	}
	if (a[n] != '\0')
		return 0;
	if (*i + 1 >= argc) {
		cli_err(-EINVAL, "option '%s' needs a value", name);
		return -1;
	}
	*val = argv[++*i];
	return 1;
}

/* Try to consume the global option at argv[*i].  Returns 1 if it was one
 * (advancing *i past a separate value), 0 if it is not, -1 on a missing
 * value. */
static int parse_one_global(struct globals *g, int argc, char **argv, int *i)
{
	int r = take_value("--file", argc, argv, i, &g->file);

	if (r)
		return r;
	r = take_value("--today", argc, argv, i, &g->today);
	if (r)
		return r;
	if (strcmp(argv[*i], "--no-color") != 0)
		return 0;
	g->no_color = true;
	return 1;
}

/* Parse leading global options; *@used is how many arguments they took. */
static int parse_globals(int argc, char **argv, struct globals *g, int *used)
{
	int i, r;

	for (i = 0; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
		r = parse_one_global(g, argc, argv, &i);
		if (r < 0)
			return -EINVAL;
		if (r > 0)
			continue;
		if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h") ||
		    !strcmp(argv[i], "--version"))
			break; /* the caller or the dispatcher handles these */
		return usage_err(&cli_root, "unknown option '%s'", argv[i]);
	}
	*used = i;
	return 0;
}

static int setup(struct cli *c, const struct globals *g)
{
	memset(c, 0, sizeof(*c));
	store_init(&c->st);
	c->out.fp = stdout;
	c->out.color = want_color(g->no_color);
	c->path = pick_path(g->file);
	c->today = platform_today();
	if (g->today && date_parse(g->today, &c->today))
		return cli_err(-EINVAL,
			       "invalid --today '%s' (expected YYYY-MM-DD)",
			       g->today);
	return 0;
}

int cli_main(int argc, char **argv)
{
	struct globals g = { NULL, NULL, false };
	struct cli c;
	int used = 0, err;

	err = parse_globals(argc - 1, argv + 1, &g, &used);
	if (err)
		return cli_exit_code(err);
	argc -= 1 + used;
	argv += 1 + used;
	if (argc > 0 && strcmp(argv[0], "--version") == 0) {
		puts("worklog " WORKLOG_VERSION);
		return EXIT_OK;
	}
	err = setup(&c, &g);
	if (err)
		return cli_exit_code(err);
	if (argc == 0)
		err = menu_run(&c);
	else
		err = cli_run(&c, argc, argv);
	if (fflush(stdout) != 0 && !err)
		err = cli_err(-EIO, "cannot write output");
	store_free(&c.st);
	return cli_exit_code(err);
}
