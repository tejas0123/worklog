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
#include <time.h>

#include "platform.h"

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <io.h>
#include <windows.h>

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif

void platform_init(void)
{
	SetConsoleOutputCP(CP_UTF8);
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
	if (MoveFileExA(from, to,
			MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
		return 0;
	return -EIO;
}

#else /* POSIX */

#include <unistd.h>

void platform_init(void)
{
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
