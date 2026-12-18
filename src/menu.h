/* See LICENSE file for copyright and license details. */

#pragma once

/*
 * Runs the menu command of the config, with `args` appended, and gives it
 * `lines`, each with its icon from `icons` (NULL for none) when the menu
 * shows icons.
 *
 * Returns the index of the chosen line, or -1 if the menu was closed.
 */
[[nodiscard]] int menu_pick(const char **lines, const char **icons, int n, int nargs, char *args[]);
