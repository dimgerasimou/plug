/* See LICENSE file for copyright and license details. */

#define _GNU_SOURCE /* FNM_CASEFOLD */

#include <errno.h>
#include <fnmatch.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

static void
vmessage(const char *fmt, va_list ap)
{
	int saved_errno = errno;

	fputs("plug: ", stderr);
	vfprintf(stderr, fmt, ap);
	if (fmt[0] && fmt[strlen(fmt) - 1] == ':')
		fprintf(stderr, " %s", strerror(saved_errno));
	fputc('\n', stderr);
}

void
die(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vmessage(fmt, ap);
	va_end(ap);

	exit(1);
}

void
warn(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vmessage(fmt, ap);
	va_end(ap);
}

char *
estrdup(const char *s)
{
	char *p = strdup(s ? s : "");

	if (!p)
		die("strdup:");

	return p;
}

void *
ecalloc(size_t n, size_t size)
{
	void *p = calloc(n, size);

	if (!p)
		die("calloc:");

	return p;
}

bool
glob_match(const char *glob, const char *s)
{
	return fnmatch(glob, s ? s : "", FNM_CASEFOLD) == 0;
}

void
json_string(FILE *f, const char *s)
{
	fputc('"', f);
	for (; s && *s; s++) {
		switch (*s) {
		case '"':  fputs("\\\"", f); break;
		case '\\': fputs("\\\\", f); break;
		case '\n': fputs("\\n", f);  break;
		case '\t': fputs("\\t", f);  break;
		default:
			if ((unsigned char)*s < 0x20)
				fprintf(f, "\\u%04x", *s);
			else
				fputc(*s, f);
		}
	}
	fputc('"', f);
}
