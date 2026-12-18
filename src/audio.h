/* See LICENSE file for copyright and license details. */

#pragma once

#include <stdint.h>

#include <pipewire/pipewire.h>

static constexpr int MAXNODES = 64;

/* An audio output or input, as PipeWire knows it. */
typedef struct {
	uint32_t         id;
	char            *name;
	char            *description;
	char            *icon;
	char            *form_factor;
	uint32_t         device;
	struct pw_proxy *proxy;
	struct spa_hook  listener;
} Node;

/*
 * Connects to PipeWire and loads the outputs, or the inputs with
 * KIND_INPUT, and which one is in use. Dies if PipeWire or WirePlumber
 * is not running.
 */
void audio_connect(int kind);
void audio_disconnect(void);

Node **audio_nodes(int *n);

/* The name of the node in use, or NULL. */
const char *audio_default(void);

/*
 * Makes `name` the default. WirePlumber moves the streams that played on
 * the old one, except those pinned to a device.
 */
void audio_set_default(const char *name);

/* A freedesktop icon name for `n`; never NULL. */
const char *audio_icon(const Node *n);

/*
 * Calls `changed` once, then after every change to the nodes or the
 * default, until SIGINT or SIGTERM.
 *
 * Returns 0, or 1 if the connection to PipeWire was lost.
 */
[[nodiscard]] int audio_watch(void (*changed)(void));
