/* See LICENSE file for copyright and license details. */

#pragma once

#include <stddef.h>
#include <stdio.h>

#define LENGTH(x) (sizeof(x) / sizeof((x)[0]))

/*
 * Prints a message to stderr and exits with 1.
 * If the format ends in ':', the error of errno follows.
 */
[[noreturn]] void die(const char *fmt, ...);

/* Like die(), without exiting. */
void warn(const char *fmt, ...);

/* strdup() and calloc() that die instead of returning NULL. */
char *estrdup(const char *s);
void *ecalloc(size_t n, size_t size);

/* Shell-style glob match, ignoring case. A NULL string is empty. */
bool glob_match(const char *glob, const char *s);

/* Writes `s` to `f` as a quoted JSON string. */
void json_string(FILE *f, const char *s);
