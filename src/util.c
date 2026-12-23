/* SPDX-License-Identifier: MIT */
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

/* A data-file line longer than this is garbage, not a worklog entry. */
#define LINE_MAX_BYTES ((size_t)16 << 20)

static bool (*alloc_hook)(size_t size);

void util_set_alloc_hook(bool (*fail)(size_t size))
{
	alloc_hook = fail;
}

void *mem_alloc(size_t size)
{
	if (alloc_hook && alloc_hook(size))
		return NULL;
	return malloc(size ? size : 1);
}

void *mem_realloc(void *p, size_t size)
{
	if (alloc_hook && alloc_hook(size))
		return NULL;
	return realloc(p, size ? size : 1);
}

char *str_ndup(const char *s, size_t n)
{
	char *copy = mem_alloc(n + 1);

	if (!copy)
		return NULL;
	memcpy(copy, s, n);
	copy[n] = '\0';
	return copy;
}

char *str_dup(const char *s)
{
	return str_ndup(s, strlen(s));
}

/* ---- vec --------------------------------------------------------------- */

void vec_init(struct vec *v, size_t esz)
{
	v->data = NULL;
	v->len = 0;
	v->cap = 0;
	v->esz = esz;
}

void vec_free(struct vec *v)
{
	free(v->data);
	v->data = NULL;
	v->len = 0;
	v->cap = 0;
}

/* Doubling gives amortised O(1) pushes; the overflow check keeps a corrupt
 * length from wrapping into a tiny allocation. */
static int vec_grow(struct vec *v)
{
	size_t cap = v->cap ? v->cap * 2 : 8;
	void *p;

	if (cap > SIZE_MAX / v->esz)
		return -ENOMEM;
	p = mem_realloc(v->data, cap * v->esz);
	if (!p)
		return -ENOMEM;
	v->data = p;
	v->cap = cap;
	return 0;
}

int vec_push(struct vec *v, const void *item)
{
	int err;

	if (v->len == v->cap) {
		err = vec_grow(v);
		if (err)
			return err;
	}
	memcpy((char *)v->data + v->len * v->esz, item, v->esz);
	v->len++;
	return 0;
}

void *vec_at(const struct vec *v, size_t i)
{
	return (char *)v->data + i * v->esz;
}

void vec_remove(struct vec *v, size_t i)
{
	char *base = v->data;

	memmove(base + i * v->esz, base + (i + 1) * v->esz,
		(v->len - i - 1) * v->esz);
	v->len--;
}

void vec_free_strs(struct vec *v)
{
	size_t i;

	for (i = 0; i < v->len; i++)
		free(*(char **)vec_at(v, i));
	vec_free(v);
}

/* ---- sb ---------------------------------------------------------------- */

void sb_init(struct sb *sb)
{
	sb->buf = NULL;
	sb->len = 0;
	sb->cap = 0;
}

void sb_free(struct sb *sb)
{
	free(sb->buf);
	sb_init(sb);
}

void sb_reset(struct sb *sb)
{
	sb->len = 0;
	if (sb->buf)
		sb->buf[0] = '\0';
}

const char *sb_str(const struct sb *sb)
{
	return sb->buf ? sb->buf : "";
}

/* Make room for @extra more bytes plus the terminating NUL. */
static int sb_reserve(struct sb *sb, size_t extra)
{
	size_t need, cap;
	char *p;

	if (extra > SIZE_MAX - sb->len - 1)
		return -ENOMEM;
	need = sb->len + extra + 1;
	if (need <= sb->cap)
		return 0;
	cap = sb->cap ? sb->cap : 64;
	while (cap < need)
		cap *= 2;
	p = mem_realloc(sb->buf, cap);
	if (!p)
		return -ENOMEM;
	sb->buf = p;
	sb->cap = cap;
	return 0;
}

int sb_addn(struct sb *sb, const char *s, size_t n)
{
	int err = sb_reserve(sb, n);

	if (err)
		return err;
	memcpy(sb->buf + sb->len, s, n);
	sb->len += n;
	sb->buf[sb->len] = '\0';
	return 0;
}

int sb_adds(struct sb *sb, const char *s)
{
	return sb_addn(sb, s, strlen(s));
}

int sb_addc(struct sb *sb, char c)
{
	return sb_addn(sb, &c, 1);
}

int sb_addf(struct sb *sb, const char *fmt, ...)
{
	va_list ap, aq;
	int n, err;

	va_start(ap, fmt);
	va_copy(aq, ap);
	n = vsnprintf(NULL, 0, fmt, ap);
	va_end(ap);
	if (n < 0) {
		va_end(aq);
		return -EINVAL;
	}
	err = sb_reserve(sb, (size_t)n);
	if (!err) {
		vsnprintf(sb->buf + sb->len, (size_t)n + 1, fmt, aq);
		sb->len += (size_t)n;
	}
	va_end(aq);
	return err;
}

char *sb_detach(struct sb *sb)
{
	char *s;

	if (!sb->buf)
		return str_dup("");
	s = sb->buf;
	sb_init(sb);
	return s;
}

int sb_getline(struct sb *sb, FILE *fp)
{
	int c, err;

	sb_reset(sb);
	while ((c = getc(fp)) != EOF && c != '\n') {
		if (sb->len >= LINE_MAX_BYTES)
			return -EFBIG;
		err = sb_addc(sb, (char)c);
		if (err)
			return err;
	}
	if (c == EOF) {
		if (ferror(fp))
			return -EIO;
		if (sb->len == 0)
			return 0;
	}
	if (sb->len && sb->buf[sb->len - 1] == '\r')
		sb->buf[--sb->len] = '\0';
	return 1;
}

/* ---- escaping ---------------------------------------------------------- */

int sb_add_escaped(struct sb *sb, const char *s)
{
	int err = 0;

	for (; *s && !err; s++) {
		switch (*s) {
		case '\\':
			err = sb_adds(sb, "\\\\");
			break;
		case '\t':
			err = sb_adds(sb, "\\t");
			break;
		case '\n':
			err = sb_adds(sb, "\\n");
			break;
		case '\r':
			err = sb_adds(sb, "\\r");
			break;
		default:
			err = sb_addc(sb, *s);
		}
	}
	return err;
}

/* Map the character after a backslash, or 0 if it is not an escape. */
static char unescape_char(char c)
{
	switch (c) {
	case '\\':
		return '\\';
	case 't':
		return '\t';
	case 'n':
		return '\n';
	case 'r':
		return '\r';
	default:
		return 0;
	}
}

int str_unescape_inplace(char *s)
{
	char *w = s;
	char c;

	for (; *s; s++) {
		if (*s != '\\') {
			*w++ = *s;
			continue;
		}
		c = unescape_char(*++s);
		if (!c)
			return -EINVAL;
		*w++ = c;
	}
	*w = '\0';
	return 0;
}

int str_unescape(const char *s, char **out)
{
	char *copy = str_dup(s);
	int err;

	if (!copy)
		return -ENOMEM;
	err = str_unescape_inplace(copy);
	if (err) {
		free(copy);
		return err;
	}
	*out = copy;
	return 0;
}

/* ---- misc string helpers ----------------------------------------------- */

static int lower(char c)
{
	return tolower((unsigned char)c);
}

bool str_ieq(const char *a, const char *b)
{
	for (; *a && *b; a++, b++)
		if (lower(*a) != lower(*b))
			return false;
	return *a == *b;
}

bool str_icontains(const char *hay, const char *needle)
{
	size_t n = strlen(needle);

	for (; *hay; hay++) {
		size_t i;

		for (i = 0; i < n && hay[i]; i++)
			if (lower(hay[i]) != lower(needle[i]))
				break;
		if (i == n)
			return true;
	}
	return n == 0;
}

char *str_trim(char *s)
{
	size_t n;

	while (isspace((unsigned char)*s))
		s++;
	n = strlen(s);
	while (n && isspace((unsigned char)s[n - 1]))
		s[--n] = '\0';
	return s;
}

size_t str_split(char *s, char sep, char **f, size_t max)
{
	size_t n = 0;

	for (;;) {
		if (n < max)
			f[n] = s;
		n++;
		s = strchr(s, sep);
		if (!s)
			break;
		*s++ = '\0';
	}
	return n > max ? max + 1 : n;
}

int str_to_long(const char *s, long min, long max, long *out)
{
	char *end;
	long v;

	if (!*s || isspace((unsigned char)*s))
		return -EINVAL;
	errno = 0;
	v = strtol(s, &end, 10);
	if (*end)
		return -EINVAL;
	if (errno == ERANGE || v < min || v > max)
		return -ERANGE;
	*out = v;
	return 0;
}

size_t str_width(const char *s)
{
	size_t w = 0;

	for (; *s; s++)
		if (((unsigned char)*s & 0xC0) != 0x80)
			w++;
	return w;
}
