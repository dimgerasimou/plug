/* See LICENSE file for copyright and license details. */

#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "util.h"

Config config = {
	.menu      = "fuzzel --dmenu -p \"$PLUG_KIND \"",
	.mark      = "● ",
	.icons     = -1,
	.on_change = "notify-send -a plug -i \"$PLUG_ICON\""
	             " -h string:x-canonical-private-synchronous:plug"
	             " \"Audio $PLUG_KIND\" \"$PLUG_DESCRIPTION\"",
};

static const char *const rule_names[NRULES] = {
	[RULE_HIDE]   = "hide",
	[RULE_RENAME] = "rename",
	[RULE_ORDER]  = "order",
	[RULE_ICON]   = "icon",
};

static char *trim(char *s);
static bool  parse_rule_section(const char *section, int *kind, int *rule);
static int   parse_icons(const char *v);
static int   add_rule(const char *path, int line, const char *section, int kind, int rule,
                      const char *key, const char *value);
static int   set_option(const char *section, const char *key, const char *value);

/* Also drops one pair of double quotes, which keep the spaces inside. */
static char *
trim(char *s)
{
	char *e;

	while (isspace((unsigned char)*s))
		s++;

	e = s + strlen(s);
	while (e > s && isspace((unsigned char)e[-1]))
		e--;
	*e = '\0';

	if (e - s >= 2 && *s == '"' && e[-1] == '"') {
		e[-1] = '\0';
		s++;
	}

	return s;
}

/* A bare [hide] is [output.hide]. */
static bool
parse_rule_section(const char *section, int *kind, int *rule)
{
	const char *name = section;

	*kind = KIND_OUTPUT;
	if (!strncmp(section, "output.", 7)) {
		name += 7;
	} else if (!strncmp(section, "input.", 6)) {
		*kind = KIND_INPUT;
		name += 6;
	}

	for (*rule = 0; *rule < NRULES; (*rule)++)
		if (!strcmp(name, rule_names[*rule]))
			return true;

	return false;
}

static int
parse_icons(const char *v)
{
	if (!strcmp(v, "auto"))
		return -1;

	return !strcmp(v, "yes") || !strcmp(v, "true") || !strcmp(v, "on") || !strcmp(v, "1");
}

static int
add_rule(const char *path, int line, const char *section, int kind, int rule,
         const char *key, const char *value)
{
	Rules *rs = &config.rules[kind];
	Rule *r;

	if (rs->count[rule] == MAXRULES) {
		warn("%s:%d: more than %d rules in [%s]", path, line, MAXRULES, section);
		return -1;
	}
	r = &rs->rule[rule][rs->count[rule]];

	if (rule == RULE_HIDE || rule == RULE_ORDER) {
		if (strcmp(key, "name") && strcmp(key, "description")) {
			warn("%s:%d: [%s] takes name = GLOB or description = GLOB",
			     path, line, section);
			return -1;
		}
		r->match = !strcmp(key, "name") ? MATCH_NAME : MATCH_DESCRIPTION;
		snprintf(r->glob, sizeof(r->glob), "%s", value);
	} else {
		snprintf(r->glob, sizeof(r->glob), "%s", key);
		snprintf(r->value, sizeof(r->value), "%s", value);
	}

	rs->count[rule]++;
	return 0;
}

static int
set_option(const char *section, const char *key, const char *value)
{
	if (!strcmp(section, "menu")) {
		if (!strcmp(key, "command"))
			snprintf(config.menu, sizeof(config.menu), "%s", value);
		else if (!strcmp(key, "mark"))
			snprintf(config.mark, sizeof(config.mark), "%s", value);
		else if (!strcmp(key, "icons"))
			config.icons = parse_icons(value);
		else
			return -1;
	} else if (!strcmp(section, "on_change") && !strcmp(key, "command")) {
		snprintf(config.on_change, sizeof(config.on_change), "%s", value);
	} else {
		return -1;
	}

	return 0;
}

void
config_load(const char *path)
{
	char buf[PATH_MAX], text[2 * MAXCOMMAND], section[32] = "";
	const char *base = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
	char *s, *eq, *key, *value;
	int line = 0, kind = 0, rule = 0;
	bool in_rules = false, known = true;
	FILE *f;

	if (path) {
		if (!(f = fopen(path, "r")))
			die("%s:", path);
	} else {
		if (base && *base)
			snprintf(buf, sizeof(buf), "%s/plug/config.ini", base);
		else if (home)
			snprintf(buf, sizeof(buf), "%s/.config/plug/config.ini", home);
		else
			return;
		path = buf;
		if (!(f = fopen(path, "r")))
			return;
	}

	while (fgets(text, sizeof(text), f)) {
		line++;
		s = trim(text);

		if (!*s || *s == '#' || *s == ';')
			continue;

		if (*s == '[') {
			if ((eq = strchr(s, ']')))
				*eq = '\0';
			snprintf(section, sizeof(section), "%s", trim(s + 1));
			in_rules = parse_rule_section(section, &kind, &rule);
			known = in_rules || !strcmp(section, "menu") || !strcmp(section, "on_change");
			if (!known)
				warn("%s:%d: unknown section [%s]", path, line, section);
			continue;
		}

		if (!(eq = strchr(s, '='))) {
			warn("%s:%d: expected key = value", path, line);
			continue;
		}
		*eq = '\0';
		key = trim(s);
		value = trim(eq + 1);

		if (in_rules)
			add_rule(path, line, section, kind, rule, key, value);
		else if (!*section)
			warn("%s:%d: %s is not in a section", path, line, key);
		else if (known && set_option(section, key, value) < 0)
			warn("%s:%d: unknown key %s in [%s]", path, line, key, section);
	}

	fclose(f);
}
