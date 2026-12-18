/* plug
 * Licensed under the GNU General Public License v3.
 *
 * Picks the default audio output, or input, of PipeWire: from a menu, by
 * name, or the next one in line. `plug watch` follows the one in use for
 * a bar.
 *
 * The devices PipeWire reports become a list of Items: renamed, hidden
 * and ordered by the rules of the config. Every command works on that list.
 *
 * To understand everything, start reading main().
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "audio.h"
#include "config.h"
#include "menu.h"
#include "util.h"

#ifndef VERSION
#define VERSION "unknown"
#endif

/* A device as the user sees it. */
typedef struct {
	Node       *node;
	const char *label;
	const char *icon;
	bool        hidden;
	int         rank;
} Item;

enum { CMD_MENU, CMD_LIST, CMD_SET, CMD_NEXT, CMD_PREV, CMD_WATCH };

static const char *const kind_names[NKINDS] = { "output", "input" };

static Item items[MAXNODES];
static int  nitems, kind;

static bool        in_use(const Item *it);
static const char *first_rule(int rule, const char *name, const char *fallback);
static int         matches(int rule, const Item *it);
static void        build_items(void);
static void        make_default(const Item *it);
static void        run_on_change(const Item *it);
static char       *menu_line(const Item *it, size_t pad);
static int         pick_from_menu(int nargs, char *args[]);
static int         pick_by_name(const char *name);
static int         pick_neighbour(int dir);
static void        list(void);
static void        print_in_use(void);
[[noreturn]] static void usage(void);

static bool
in_use(const Item *it)
{
	const char *name = audio_default();

	return name && !strcmp(it->node->name, name);
}

static const char *
first_rule(int rule, const char *name, const char *fallback)
{
	const Rules *rs = &config.rules[kind];

	for (int i = 0; i < rs->count[rule]; i++)
		if (glob_match(rs->rule[rule][i].glob, name))
			return rs->rule[rule][i].value;

	return fallback;
}

/* Returns the index of the first matching line, or -1. */
static int
matches(int rule, const Item *it)
{
	const Rules *rs = &config.rules[kind];

	for (int i = 0; i < rs->count[rule]; i++) {
		const Rule *r = &rs->rule[rule][i];

		if (glob_match(r->glob, r->match == MATCH_NAME ? it->node->name : it->label))
			return i;
	}

	return -1;
}

/* Renaming comes first, so description globs see the label that is shown. */
static void
build_items(void)
{
	const Rules *rs = &config.rules[kind];
	Node **nodes = audio_nodes(&nitems);
	Item tmp;

	for (int i = 0; i < nitems; i++) {
		Item *it = &items[i];

		it->node = nodes[i];
		it->label = first_rule(RULE_RENAME, it->node->name, it->node->description);
		it->icon = first_rule(RULE_ICON, it->node->name, audio_icon(it->node));
		it->hidden = matches(RULE_HIDE, it) >= 0 && !in_use(it);
		it->rank = matches(RULE_ORDER, it);
		if (it->rank < 0)
			it->rank = rs->count[RULE_ORDER];
	}

	for (int i = 1; i < nitems; i++) {
		for (int j = i; j > 0 && items[j - 1].rank > items[j].rank; j--) {
			tmp = items[j];
			items[j] = items[j - 1];
			items[j - 1] = tmp;
		}
	}
}

static void
make_default(const Item *it)
{
	if (in_use(it))
		return;

	audio_set_default(it->node->name);
	run_on_change(it);
}

static void
run_on_change(const Item *it)
{
	if (!config.on_change[0])
		return;

	if (fork() == 0) {
		setsid();
		setenv("PLUG_NAME", it->node->name, 1);
		setenv("PLUG_DESCRIPTION", it->label, 1);
		setenv("PLUG_ICON", it->icon, 1);
		execl("/bin/sh", "sh", "-c", config.on_change, nullptr);
		_exit(127);
	}
}

/*
 * "● Label", with the others indented to line up. Two devices with the
 * same label get their names added, so the chosen line is never ambiguous.
 */
static char *
menu_line(const Item *it, size_t pad)
{
	const char *mark = in_use(it) ? config.mark : "";
	int indent = in_use(it) ? 0 : (int)pad;
	bool twin = false;
	size_t len;
	char *line;

	for (int i = 0; i < nitems; i++)
		twin |= &items[i] != it && !items[i].hidden && !strcmp(items[i].label, it->label);

	len = strlen(config.mark) + pad + strlen(it->label) + strlen(it->node->name) + 8;
	line = ecalloc(len, 1);
	if (twin)
		snprintf(line, len, "%*s%s (%s)", indent, mark, it->label, it->node->name);
	else
		snprintf(line, len, "%*s%s", indent, mark, it->label);

	return line;
}

static int
pick_from_menu(int nargs, char *args[])
{
	const char *lines[MAXNODES], *icons[MAXNODES];
	int shown[MAXNODES], n = 0, pick;
	size_t pad = 0;

	/* columns, not bytes: the mark is usually not ASCII */
	for (const char *m = config.mark; *m; m++)
		pad += ((unsigned char)*m & 0xC0) != 0x80;

	for (int i = 0; i < nitems; i++) {
		if (items[i].hidden)
			continue;
		lines[n] = menu_line(&items[i], pad);
		icons[n] = items[i].icon;
		shown[n++] = i;
	}

	pick = menu_pick(lines, icons, n, nargs, args);

	for (int i = 0; i < n; i++)
		free((char *)lines[i]);

	return pick < 0 ? -1 : shown[pick];
}

static int
pick_by_name(const char *name)
{
	for (int i = 0; i < nitems; i++)
		if (!strcmp(items[i].node->name, name) || !strcmp(items[i].label, name))
			return i;

	die("no %s %s (see plug%s list)", kind_names[kind], name, kind == KIND_INPUT ? " -i" : "");
}

static int
pick_neighbour(int dir)
{
	int shown[MAXNODES], n = 0, at = -1;

	for (int i = 0; i < nitems; i++) {
		if (items[i].hidden)
			continue;
		if (in_use(&items[i]))
			at = n;
		shown[n++] = i;
	}

	if (!n)
		return -1;
	if (at < 0)
		return shown[0];

	return shown[(at + dir + n) % n];
}

static void
list(void)
{
	for (int i = 0; i < nitems; i++)
		printf("%c %s\t%s\n", in_use(&items[i]) ? '*' : items[i].hidden ? '-' : ' ',
		       items[i].node->name, items[i].label);
}

/* Prints a line only when it differs from the last one. */
static void
print_in_use(void)
{
	static char *last;
	const Item *it = nullptr;
	char *line = nullptr;
	size_t len = 0;
	FILE *f;

	build_items();
	for (int i = 0; i < nitems; i++)
		if (in_use(&items[i]))
			it = &items[i];

	if (!(f = open_memstream(&line, &len)))
		die("open_memstream:");
	if (it) {
		fputs("{\"text\":", f);        json_string(f, it->label);
		fputs(",\"alt\":", f);         json_string(f, it->icon);
		fputs(",\"tooltip\":", f);     json_string(f, it->node->name);
		fputs(",\"class\":", f);       json_string(f, kind_names[kind]);
		fputs(",\"name\":", f);        json_string(f, it->node->name);
		fputs(",\"description\":", f); json_string(f, it->label);
		fputs(",\"icon\":", f);        json_string(f, it->icon);
		fputs("}", f);
	} else {
		fputs("{\"text\":\"\",\"class\":\"none\"}", f);
	}
	fclose(f);

	if (last && !strcmp(last, line)) {
		free(line);
		return;
	}

	puts(line);
	fflush(stdout);
	free(last);
	last = line;
}

static void
usage(void)
{
	fputs("usage: plug [-i] [-c FILE] [menu] [-- MENU-ARG...]\n"
	      "       plug [-i] [-c FILE] list|next|prev|watch\n"
	      "       plug [-i] [-c FILE] set DEVICE\n"
	      "       plug -v\n"
	      "  -i  inputs instead of outputs\n",
	      stderr);
	exit(2);
}

int
main(int argc, char *argv[])
{
	static const char *const cmds[] = {
		[CMD_MENU] = "menu", [CMD_LIST] = "list", [CMD_SET]   = "set",
		[CMD_NEXT] = "next", [CMD_PREV] = "prev", [CMD_WATCH] = "watch",
	};
	const char *config_path = nullptr;
	int c, cmd = CMD_MENU, pick = -1, ret = 0, after_dashes;

	while ((c = getopt(argc, argv, "+c:ivh")) != -1) {
		switch (c) {
		case 'c': config_path = optarg; break;
		case 'i': kind = KIND_INPUT; break;
		case 'v': puts("plug " VERSION); return 0;
		default:  usage();
		}
	}

	/* getopt() eats the "--" before menu arguments */
	after_dashes = optind > 1 && !strcmp(argv[optind - 1], "--");
	argc -= optind;
	argv += optind;

	if (argc && !after_dashes && strcmp(argv[0], "--")) {
		for (cmd = 0; cmd < (int)LENGTH(cmds) && strcmp(argv[0], cmds[cmd]); cmd++)
			;
		if (cmd == (int)LENGTH(cmds))
			usage();
		argc--;
		argv++;
	}

	if (cmd == CMD_MENU && argc && !strcmp(argv[0], "--")) {
		argc--;
		argv++;
	} else if (cmd == CMD_MENU ? argc && !after_dashes : argc != (cmd == CMD_SET)) {
		usage();
	}

	setenv("PLUG_KIND", kind_names[kind], 1);
	config_load(config_path);
	audio_connect(kind);
	build_items();

	if (!nitems && cmd != CMD_WATCH)
		die("no audio %ss", kind_names[kind]);

	switch (cmd) {
	case CMD_MENU:  pick = pick_from_menu(argc, argv);   break;
	case CMD_LIST:  list();                              break;
	case CMD_SET:   pick = pick_by_name(argv[0]);        break;
	case CMD_NEXT:  pick = pick_neighbour(1);            break;
	case CMD_PREV:  pick = pick_neighbour(-1);           break;
	case CMD_WATCH: ret = audio_watch(print_in_use);     break;
	}

	if (pick >= 0)
		make_default(&items[pick]);

	audio_disconnect();
	return ret;
}
