/* SPDX-License-Identifier: MIT */
/*
 * platform.h - the ONLY place where operating systems differ.
 *
 * Everything else in the program is plain C11 and must not include a
 * system header or test _WIN32.  If you need a new OS service, add a
 * function here and implement it for both platforms in platform.c.
 */
#ifndef WORKLOG_PLATFORM_H
#define WORKLOG_PLATFORM_H

#include <stdbool.h>
#include <stdio.h>

#include "date.h"

/**
 * platform_args - get the command line as UTF-8
 * @argc: receives the argument count
 * @argv: the vector main() received
 *
 * Why: on Windows main() delivers arguments in the ANSI code page, which
 * would store "Jos\xe9" as invalid UTF-8 in the data file.  Elsewhere this
 * returns @argv unchanged.
 *
 * Return: a vector to use instead of @argv; release it with
 * platform_args_free().  Falls back to @argv itself if conversion fails.
 */
char **platform_args(int *argc, char **argv);

/** platform_args_free - release what platform_args() returned. */
void platform_args_free(char **orig, char **args);

/**
 * platform_fopen - fopen() with a UTF-8 path on every platform
 * @path: file name in UTF-8 (borrowed)
 * @mode: fopen mode; always use a binary mode ("rb", "wb")
 *
 * Return: the stream, or NULL with errno set.
 */
FILE *platform_fopen(const char *path, const char *mode);

/** platform_remove - remove() with a UTF-8 path.  Return: 0 or -1. */
int platform_remove(const char *path);

/**
 * platform_init - one-time setup at program start
 *
 * On Windows this switches the console to UTF-8; elsewhere it does nothing.
 */
void platform_init(void);

/**
 * platform_stdout_color - may we emit ANSI colour codes on stdout?
 *
 * True only when stdout is a terminal that understands them (on Windows
 * this enables virtual-terminal processing).  The NO_COLOR convention is
 * handled by the caller.
 */
bool platform_stdout_color(void);

/** platform_stdin_is_tty - true if stdin is an interactive terminal. */
bool platform_stdin_is_tty(void);

/**
 * platform_fsync - force a stream's data to stable storage
 * @fp: stream; flushed first
 *
 * Return: 0 or a negative errno value.
 */
int platform_fsync(FILE *fp);

/**
 * platform_replace_file - rename @from over @to, replacing it atomically
 * @from: existing file (borrowed path)
 * @to: destination, may or may not exist (borrowed path)
 *
 * Why: plain rename() fails on Windows if the target exists, but the
 * atomic replace is what keeps the data file safe from a crash.
 *
 * Return: 0 or a negative errno value.
 */
int platform_replace_file(const char *from, const char *to);

/** platform_today - the current local date. */
struct date platform_today(void);

#endif /* WORKLOG_PLATFORM_H */
