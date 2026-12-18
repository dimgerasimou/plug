/* See LICENSE file for copyright and license details. */

#include <errno.h>
#include <libgen.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "config.h"
#include "menu.h"
#include "util.h"

static bool  wants_icons(void);
static pid_t spawn(int nargs, char *args[], int *to, int *from);

/* auto: the menus known to read rofi's "text\0icon\x1fname" lines */
static bool
wants_icons(void)
{
	char cmd[MAXCOMMAND], *prog;

	if (config.icons >= 0)
		return config.icons != 0;

	snprintf(cmd, sizeof(cmd), "%s", config.menu);
	if (!(prog = strtok(cmd, " \t")))
		return false;
	prog = basename(prog);

	return !strcmp(prog, "fuzzel") || !strcmp(prog, "rofi");
}

static pid_t
spawn(int nargs, char *args[], int *to, int *from)
{
	char script[MAXCOMMAND + 16];
	const char **argv;
	int in[2], out[2];
	pid_t pid;

	/* the menu's own arguments arrive as "$@" */
	snprintf(script, sizeof(script), "%s \"$@\"", config.menu);
	argv = ecalloc((size_t)nargs + 5, sizeof(*argv));
	argv[0] = "sh";
	argv[1] = "-c";
	argv[2] = script;
	argv[3] = "plug";
	for (int i = 0; i < nargs; i++)
		argv[4 + i] = args[i];

	if (pipe(in) < 0 || pipe(out) < 0)
		die("pipe:");
	if ((pid = fork()) < 0)
		die("fork:");

	if (pid == 0) {
		dup2(in[0], STDIN_FILENO);
		dup2(out[1], STDOUT_FILENO);
		close(in[0]);
		close(in[1]);
		close(out[0]);
		close(out[1]);
		execv("/bin/sh", (char *const *)argv);
		_exit(127);
	}

	free(argv);
	close(in[0]);
	close(out[1]);
	*to = in[1];
	*from = out[0];

	return pid;
}

int
menu_pick(const char **lines, const char **icons, int n, int nargs, char *args[])
{
	char chosen[1024];
	int to, from, status;
	bool icon = wants_icons();
	size_t len = 0;
	ssize_t r;
	pid_t pid;
	FILE *f;

	pid = spawn(nargs, args, &to, &from);

	if (!(f = fdopen(to, "w")))
		die("fdopen:");
	for (int i = 0; i < n; i++) {
		fputs(lines[i], f);
		if (icon && icons[i])
			fprintf(f, "%c%s%c%s", '\0', "icon", '\x1f', icons[i]);
		fputc('\n', f);
	}
	fclose(f);

	while (len < sizeof(chosen) - 1
	       && (r = read(from, chosen + len, sizeof(chosen) - 1 - len)) > 0)
		len += (size_t)r;
	close(from);
	chosen[len] = '\0';
	chosen[strcspn(chosen, "\n")] = '\0';

	while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
		;
	if (WIFEXITED(status) && WEXITSTATUS(status) == 127)
		die("menu command failed: %s", config.menu);

	for (int i = 0; i < n; i++)
		if (!strcmp(chosen, lines[i]))
			return i;

	return -1;
}
