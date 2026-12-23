/* SPDX-License-Identifier: MIT */
/*
 * util.h - allocation, dynamic arrays, string builder and string helpers.
 *
 * Conventions used across the whole code base:
 *  - functions return 0 on success or a negative errno value;
 *  - "init" functions never allocate, "free" functions never fail;
 *  - every function says whether it BORROWS or TAKES OWNERSHIP of pointers.
 */
#ifndef WORKLOG_UTIL_H
#define WORKLOG_UTIL_H

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* Not part of ISO C; every platform we target defines it or has no clash. */
#ifndef EBADMSG
#define EBADMSG 74
#endif

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

/* Let the compiler check printf-style calls.  MinGW has two printf flavours
 * and names the right one for us when __USE_MINGW_ANSI_STDIO is set. */
#if defined(__MINGW_PRINTF_FORMAT)
#define PRINTF_LIKE(fmt, first)                                                \
	__attribute__((format(__MINGW_PRINTF_FORMAT, fmt, first)))
#elif defined(__GNUC__)
#define PRINTF_LIKE(fmt, first) __attribute__((format(printf, fmt, first)))
#else
#define PRINTF_LIKE(fmt, first)
#endif

/* ---- allocation -------------------------------------------------------- */

/**
 * util_set_alloc_hook - install a fault-injection hook (tests only)
 * @fail: called before every allocation with the request size; returning
 *        true makes that allocation fail.  NULL removes the hook.
 *
 * Why: out-of-memory paths are otherwise untestable.  All allocation in
 * this program goes through mem_alloc(), mem_realloc() and str_dup().
 */
void util_set_alloc_hook(bool (*fail)(size_t size));

/**
 * mem_alloc - allocate @size bytes
 * @size: number of bytes; 0 is rounded up to 1 so NULL always means failure
 *
 * Return: new block (release with free()) or NULL on failure.
 */
void *mem_alloc(size_t size);

/**
 * mem_realloc - resize a block obtained from mem_alloc()
 * @p: block to resize, or NULL; left untouched when this fails
 * @size: new size in bytes
 *
 * Return: the (possibly moved) block, or NULL on failure.
 */
void *mem_realloc(void *p, size_t size);

/**
 * str_dup - copy a string
 * @s: string to copy (borrowed)
 *
 * Return: new string owned by the caller, or NULL on failure.
 */
char *str_dup(const char *s);

/**
 * str_ndup - copy at most @n bytes of a string
 * @s: source (borrowed)
 * @n: maximum number of bytes to copy
 *
 * Return: new NUL-terminated string owned by the caller, or NULL.
 */
char *str_ndup(const char *s, size_t n);

/* ---- dynamic array ----------------------------------------------------- */

/*
 * A vec stores elements of one fixed size contiguously and doubles its
 * capacity when full.  It copies elements in, so a vec of structs owns the
 * structs but knows nothing about what they point to: the owner of the vec
 * is responsible for freeing the members first.
 */
struct vec {
	void *data;
	size_t len;
	size_t cap;
	size_t esz;
};

/**
 * vec_init - prepare an empty vector (does not allocate)
 * @v: vector to initialise
 * @esz: size of one element in bytes
 */
void vec_init(struct vec *v, size_t esz);

/**
 * vec_free - release the buffer; elements are NOT freed
 * @v: vector to release; it is reusable after this call
 */
void vec_free(struct vec *v);

/**
 * vec_push - append a copy of an element
 * @v: vector
 * @item: element to copy in (borrowed, @v->esz bytes)
 *
 * Return: 0, or -ENOMEM (vector unchanged) if it could not grow.
 */
int vec_push(struct vec *v, const void *item);

/**
 * vec_at - address of element @i
 * @v: vector
 * @i: index, must be below @v->len
 *
 * Return: pointer into the buffer; invalidated by the next vec_push().
 */
void *vec_at(const struct vec *v, size_t i);

/**
 * vec_remove - delete element @i, keeping the order of the others
 * @v: vector
 * @i: index, must be below @v->len
 */
void vec_remove(struct vec *v, size_t i);

/**
 * vec_free_strs - free a vector of char * and the strings it holds
 * @v: vector whose elements are owned strings
 */
void vec_free_strs(struct vec *v);

/* ---- string builder ---------------------------------------------------- */

/* Always NUL-terminated once non-empty; sb_str() hides the empty case. */
struct sb {
	char *buf;
	size_t len;
	size_t cap;
};

/** sb_init - prepare an empty builder (does not allocate). */
void sb_init(struct sb *sb);

/** sb_free - release the buffer; the builder is reusable afterwards. */
void sb_free(struct sb *sb);

/** sb_reset - empty the builder but keep its buffer for reuse. */
void sb_reset(struct sb *sb);

/**
 * sb_str - the contents as a C string
 * @sb: builder (borrowed)
 *
 * Return: never NULL; valid until the next modification.
 */
const char *sb_str(const struct sb *sb);

/**
 * sb_addn - append @n bytes
 * @sb: builder
 * @s: bytes to append (borrowed)
 * @n: number of bytes
 *
 * Return: 0 or -ENOMEM.
 */
int sb_addn(struct sb *sb, const char *s, size_t n);

/** sb_adds - append a C string; Return: 0 or -ENOMEM. */
int sb_adds(struct sb *sb, const char *s);

/** sb_addc - append one character; Return: 0 or -ENOMEM. */
int sb_addc(struct sb *sb, char c);

/** sb_addf - append printf-style text; Return: 0, -ENOMEM or -EINVAL. */
int sb_addf(struct sb *sb, const char *fmt, ...) PRINTF_LIKE(2, 3);

/**
 * sb_detach - hand the contents to the caller
 * @sb: builder; it is empty and reusable afterwards
 *
 * Return: owned, NUL-terminated string (free() it), or NULL on failure
 * (the builder keeps its contents in that case).
 */
char *sb_detach(struct sb *sb);

/**
 * sb_getline - read one line, without its line ending
 * @sb: receives the line (it is reset first)
 * @fp: stream opened in binary mode
 *
 * Accepts LF and CRLF so that files written on Windows load everywhere.
 *
 * Return: 1 if a line was read, 0 at end of file, -ENOMEM, -EIO, or -EFBIG
 * if the line is absurdly long (which means the file is not ours).
 */
int sb_getline(struct sb *sb, FILE *fp);

/* ---- string helpers ---------------------------------------------------- */

/**
 * sb_add_escaped - append @s with \, TAB, LF and CR escaped
 * @sb: builder
 * @s: text to escape (borrowed)
 *
 * The result never contains a raw tab or newline, so it is safe as one
 * field of the tab-separated data file.
 *
 * Return: 0 or -ENOMEM.
 */
int sb_add_escaped(struct sb *sb, const char *s);

/**
 * str_unescape - undo sb_add_escaped()
 * @s: escaped text (borrowed)
 * @out: receives a new string owned by the caller
 *
 * Return: 0, -EINVAL on a bad escape sequence (a lone trailing backslash
 * included), or -ENOMEM.
 */
int str_unescape(const char *s, char **out);

/**
 * str_unescape_inplace - undo sb_add_escaped() without allocating
 * @s: escaped text, modified in place (the result is never longer)
 *
 * Return: 0 or -EINVAL on a bad escape; @s is then unspecified.
 */
int str_unescape_inplace(char *s);

/** str_ieq - ASCII case-insensitive equality. */
bool str_ieq(const char *a, const char *b);

/** str_icontains - ASCII case-insensitive substring test. */
bool str_icontains(const char *hay, const char *needle);

/**
 * str_trim - strip leading and trailing white space in place
 * @s: modifiable string
 *
 * Return: pointer into @s (not a new allocation).
 */
char *str_trim(char *s);

/**
 * str_split - split @s on @sep in place
 * @s: modifiable string; separators are overwritten with NUL
 * @sep: separator character
 * @f: receives pointers to the fields (into @s)
 * @max: capacity of @f
 *
 * Return: number of fields found; @max + 1 means "too many fields".
 */
size_t str_split(char *s, char sep, char **f, size_t max);

/**
 * str_to_long - strict decimal parse
 * @s: text, must be entirely a number
 * @min: smallest accepted value
 * @max: largest accepted value
 * @out: receives the value
 *
 * Return: 0, -EINVAL for junk or empty input, -ERANGE outside the range.
 */
int str_to_long(const char *s, long min, long max, long *out);

/** str_width - display columns of UTF-8 text (code points, not bytes). */
size_t str_width(const char *s);

#endif /* WORKLOG_UTIL_H */
