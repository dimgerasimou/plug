/* See LICENSE file for copyright and license details. */

#pragma once

static constexpr int MAXRULES   = 64;
static constexpr int MAXCOMMAND = 1024;

enum { KIND_OUTPUT, KIND_INPUT, NKINDS };
enum { MATCH_NAME, MATCH_DESCRIPTION };
enum { RULE_HIDE, RULE_RENAME, RULE_ORDER, RULE_ICON, NRULES };

/*
 * One line of a rule section. [hide] and [order] match `glob` against the
 * name or the description. [rename] and [icon] match it against the name
 * and use `value`.
 */
typedef struct {
	int  match;
	char glob[256];
	char value[256];
} Rule;

typedef struct {
	Rule rule[NRULES][MAXRULES];
	int  count[NRULES];
} Rules;

typedef struct {
	char  menu[MAXCOMMAND];
	char  mark[64];
	int   icons; /* 1 yes, 0 no, -1 auto */
	char  on_change[MAXCOMMAND];
	Rules rules[NKINDS];
} Config;

extern Config config;

/*
 * Reads `path`, or $XDG_CONFIG_HOME/plug/config.ini when NULL, over the
 * defaults. A missing default file is not an error, a missing `path` is.
 * Mistakes are reported with their line and skipped.
 */
void config_load(const char *path);
