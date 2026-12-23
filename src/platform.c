/* SPDX-License-Identifier: MIT */
/*
 * platform.c - Windows and POSIX implementations of platform.h.
 */
#ifndef _WIN32
/* Strict -std=c11 hides fileno(), isatty() and fsync(); ask for them. */
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "platform.h"

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <io.h>
#include <windows.h>
#include <shellapi.h>

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif

#ifdef _MSC_VER
#pragma comment(lib, "shell32.lib")
#endif

void platform_init(void)
{
	SetConsoleOutputCP(CP_UTF8);
	SetConsoleCP(CP_UTF8);
}

/* UTF-8 to a new UTF-16 string; NULL on failure. */
static wchar_t *to_wide(const char *s)
{
	int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
	wchar_t *w = n > 0 ? malloc((size_t)n * sizeof(*w)) : NULL;

	if (w && !MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n)) {
		free(w);
		w = NULL;
	}
	return w;
}

/* UTF-16 to a new UTF-8 string; NULL on failure. */
static char *to_utf8(const wchar_t *w)
{
	int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
	char *s = n > 0 ? malloc((size_t)n) : NULL;

	if (s && !WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL)) {
		free(s);
		s = NULL;
	}
	return s;
}

char **platform_args(int *argc, char **argv)
{
	int wargc = 0, i;
	wchar_t **wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
	char **args;

	if (!wargv)
		return argv;
	args = calloc((size_t)wargc + 1, sizeof(*args));
	for (i = 0; args && i < wargc; i++) {
		args[i] = to_utf8(wargv[i]);
		if (!args[i]) {
			platform_args_free(argv, args);
			args = NULL;
		}
	}
	LocalFree(wargv);
	if (!args)
		return argv;
	*argc = wargc;
	return args;
}

void platform_args_free(char **orig, char **args)
{
	int i;

	if (args == orig)
		return;
	for (i = 0; args[i]; i++)
		free(args[i]);
	free(args);
}

FILE *platform_fopen(const char *path, const char *mode)
{
	wchar_t *wpath = to_wide(path), *wmode = to_wide(mode);
	FILE *fp = NULL;

	if (wpath && wmode)
		fp = _wfopen(wpath, wmode);
	else
		errno = ENOMEM;
	free(wpath);
	free(wmode);
	return fp;
}

int platform_remove(const char *path)
{
	wchar_t *w = to_wide(path);
	int rc = -1;

	if (w)
		rc = _wremove(w);
	free(w);
	return rc;
}

bool platform_stdout_color(void)
{
	HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
	DWORD mode;

	if (!_isatty(_fileno(stdout)) || !GetConsoleMode(h, &mode))
		return false;
	return SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) !=
	       0;
}

bool platform_stdin_is_tty(void)
{
	return _isatty(_fileno(stdin)) != 0;
}

int platform_fsync(FILE *fp)
{
	if (fflush(fp) != 0)
		return -EIO;
	return _commit(_fileno(fp)) == 0 ? 0 : -EIO;
}

int platform_replace_file(const char *from, const char *to)
{
	wchar_t *wfrom = to_wide(from), *wto = to_wide(to);
	int err = -ENOMEM;

	if (wfrom && wto)
		err = MoveFileExW(wfrom, wto,
				  MOVEFILE_REPLACE_EXISTING |
					  MOVEFILE_WRITE_THROUGH) ?
			      0 :
			      -EIO;
	free(wfrom);
	free(wto);
	return err;
}

#else /* POSIX */

#include <unistd.h>

void platform_init(void)
{
}

char **platform_args(int *argc, char **argv)
{
	(void)argc;
	return argv;
}

void platform_args_free(char **orig, char **args)
{
	(void)orig;
	(void)args;
}

FILE *platform_fopen(const char *path, const char *mode)
{
	return fopen(path, mode);
}

int platform_remove(const char *path)
{
	return remove(path);
}

bool platform_stdout_color(void)
{
	return isatty(fileno(stdout)) != 0;
}

bool platform_stdin_is_tty(void)
{
	return isatty(fileno(stdin)) != 0;
}

int platform_fsync(FILE *fp)
{
	if (fflush(fp) != 0)
		return -EIO;
	return fsync(fileno(fp)) == 0 ? 0 : -EIO;
}

int platform_replace_file(const char *from, const char *to)
{
	/* rename(2) replaces an existing target atomically. */
	return rename(from, to) == 0 ? 0 : -errno;
}

#endif

struct date platform_today(void)
{
	time_t now = time(NULL);
	struct tm *tm = localtime(&now);
	struct date d = { 1970, 1, 1 };

	if (tm) {
		d.y = tm->tm_year + 1900;
		d.m = tm->tm_mon + 1;
		d.d = tm->tm_mday;
	}
	return d;
}
