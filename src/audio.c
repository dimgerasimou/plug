/* See LICENSE file for copyright and license details. */

#include <signal.h>
#include <stdlib.h>
#include <string.h>

#include <pipewire/pipewire.h>
#include <pipewire/extensions/metadata.h>
#include <spa/utils/result.h>

#include "audio.h"
#include "config.h"
#include "util.h"

static constexpr int MAXDEVICES = 64;

typedef struct {
	uint32_t         id;
	char            *icon;
	char            *form_factor;
	char            *bus;
	struct pw_proxy *proxy;
	struct spa_hook  listener;
} Device;

static struct {
	struct pw_main_loop *loop;
	struct pw_context   *context;
	struct pw_core      *core;
	struct pw_registry  *registry;
	struct pw_metadata  *metadata;
	struct spa_hook      core_listener, registry_listener, metadata_listener;
	uint32_t             metadata_id;
	int                  seq;
	bool                 lost, watching;
	void               (*changed)(void);
} pw = { .metadata_id = SPA_ID_INVALID };

static const char *const media_class[NKINDS] = { "Audio/Sink", "Audio/Source" };

static const char *const in_use_key[NKINDS] = {
	"default.audio.sink",
	"default.audio.source",
};
static const char *const chosen_key[NKINDS] = {
	"default.configured.audio.sink",
	"default.configured.audio.source",
};

static int kind;

static Node   *nodes[MAXNODES];
static Device *devices[MAXDEVICES];
static int     nnodes, ndevices;
static char   *in_use;

static void  notify(void);
static char *json_name(const char *json);
static void  set_prop(char **dst, const struct spa_dict *props, const char *key);
static void  node_info(void *data, const struct pw_node_info *info);
static void  device_info(void *data, const struct pw_device_info *info);
static void  add_node(uint32_t id, const char *type, const struct spa_dict *props);
static void  add_device(uint32_t id, const char *type);
static void  global_added(void *, uint32_t id, uint32_t, const char *type, uint32_t,
                          const struct spa_dict *props);
static void  free_node(Node *n);
static void  free_device(Device *d);
static void  global_removed(void *, uint32_t id);
static int   metadata_property(void *, uint32_t subject, const char *key, const char *,
                               const char *value);
static void  core_done(void *, uint32_t id, int seq);
static void  core_error(void *, uint32_t id, int, int res, const char *message);
static void  roundtrip(void);
static const Device *device_of(const Node *n);
static void  on_signal(void *, int);

static const struct pw_node_events node_events = {
	PW_VERSION_NODE_EVENTS, .info = node_info,
};
static const struct pw_device_events device_events = {
	PW_VERSION_DEVICE_EVENTS, .info = device_info,
};
static const struct pw_core_events core_events = {
	PW_VERSION_CORE_EVENTS, .done = core_done, .error = core_error,
};
static const struct pw_registry_events registry_events = {
	PW_VERSION_REGISTRY_EVENTS, .global = global_added, .global_remove = global_removed,
};
static const struct pw_metadata_events metadata_events = {
	PW_VERSION_METADATA_EVENTS, .property = metadata_property,
};

static void
notify(void)
{
	if (pw.watching && pw.changed)
		pw.changed();
}

static char *
json_name(const char *json)
{
	const char *p;
	char *out, *o;

	if (!json || !(p = strstr(json, "\"name\"")))
		return nullptr;

	p += 6;
	while (*p == ' ' || *p == ':')
		p++;
	if (*p++ != '"')
		return nullptr;

	o = out = ecalloc(strlen(p) + 1, 1);
	for (; *p && *p != '"'; p++) {
		if (*p == '\\' && p[1])
			p++;
		*o++ = *p;
	}
	*o = '\0';

	return out;
}

static void
set_prop(char **dst, const struct spa_dict *props, const char *key)
{
	const char *s = spa_dict_lookup(props, key);

	if (!s)
		return;

	free(*dst);
	*dst = estrdup(s);
}

static void
node_info(void *data, const struct pw_node_info *info)
{
	Node *n = data;
	const char *s;

	if (!(info->change_mask & PW_NODE_CHANGE_MASK_PROPS) || !info->props)
		return;

	if ((s = spa_dict_lookup(info->props, PW_KEY_NODE_DESCRIPTION))
	    || (s = spa_dict_lookup(info->props, PW_KEY_NODE_NICK))) {
		free(n->description);
		n->description = estrdup(s);
	}
	if ((s = spa_dict_lookup(info->props, PW_KEY_DEVICE_ID)))
		n->device = (uint32_t)strtoul(s, nullptr, 10);
	set_prop(&n->icon, info->props, PW_KEY_DEVICE_ICON_NAME);
	set_prop(&n->form_factor, info->props, PW_KEY_DEVICE_FORM_FACTOR);

	notify();
}

static void
device_info(void *data, const struct pw_device_info *info)
{
	Device *d = data;

	if (!(info->change_mask & PW_DEVICE_CHANGE_MASK_PROPS) || !info->props)
		return;

	set_prop(&d->icon, info->props, PW_KEY_DEVICE_ICON_NAME);
	set_prop(&d->form_factor, info->props, PW_KEY_DEVICE_FORM_FACTOR);
	set_prop(&d->bus, info->props, PW_KEY_DEVICE_BUS);

	notify();
}

/* The registry only shows a few properties: the rest arrive in node_info(). */
static void
add_node(uint32_t id, const char *type, const struct spa_dict *props)
{
	const char *class = spa_dict_lookup(props, PW_KEY_MEDIA_CLASS);
	const char *name = spa_dict_lookup(props, PW_KEY_NODE_NAME);
	const char *s;
	Node *n;

	if (!class || strcmp(class, media_class[kind]) || !name || nnodes == MAXNODES)
		return;

	n = nodes[nnodes++] = ecalloc(1, sizeof(*n));
	n->id = id;
	n->name = estrdup(name);

	if (!(s = spa_dict_lookup(props, PW_KEY_NODE_DESCRIPTION))
	    && !(s = spa_dict_lookup(props, PW_KEY_NODE_NICK)))
		s = name;
	n->description = estrdup(s);

	n->device = SPA_ID_INVALID;
	if ((s = spa_dict_lookup(props, PW_KEY_DEVICE_ID)))
		n->device = (uint32_t)strtoul(s, nullptr, 10);

	if ((n->proxy = pw_registry_bind(pw.registry, id, type, PW_VERSION_NODE, 0)))
		pw_proxy_add_object_listener(n->proxy, &n->listener, &node_events, n);

	notify();
}

static void
add_device(uint32_t id, const char *type)
{
	Device *d;

	if (ndevices == MAXDEVICES)
		return;

	d = devices[ndevices++] = ecalloc(1, sizeof(*d));
	d->id = id;

	if ((d->proxy = pw_registry_bind(pw.registry, id, type, PW_VERSION_DEVICE, 0)))
		pw_proxy_add_object_listener(d->proxy, &d->listener, &device_events, d);
}

static void
global_added(void *, uint32_t id, uint32_t, const char *type,
             uint32_t, const struct spa_dict *props)
{
	const char *s;

	if (!props)
		return;

	if (!strcmp(type, PW_TYPE_INTERFACE_Node)) {
		add_node(id, type, props);
	} else if (!strcmp(type, PW_TYPE_INTERFACE_Device)) {
		add_device(id, type);
	} else if (!strcmp(type, PW_TYPE_INTERFACE_Metadata)) {
		if ((s = spa_dict_lookup(props, PW_KEY_METADATA_NAME)) && !strcmp(s, "default"))
			pw.metadata_id = id;
	}
}

static void
free_node(Node *n)
{
	if (n->proxy) {
		spa_hook_remove(&n->listener);
		pw_proxy_destroy(n->proxy);
	}
	free(n->name);
	free(n->description);
	free(n->icon);
	free(n->form_factor);
	free(n);
}

static void
free_device(Device *d)
{
	if (d->proxy) {
		spa_hook_remove(&d->listener);
		pw_proxy_destroy(d->proxy);
	}
	free(d->icon);
	free(d->form_factor);
	free(d->bus);
	free(d);
}

static void
global_removed(void *, uint32_t id)
{
	for (int i = 0; i < nnodes; i++) {
		if (nodes[i]->id != id)
			continue;
		free_node(nodes[i]);
		memmove(&nodes[i], &nodes[i + 1], (size_t)(nnodes - i - 1) * sizeof(*nodes));
		nnodes--;
		notify();
		return;
	}

	for (int i = 0; i < ndevices; i++) {
		if (devices[i]->id != id)
			continue;
		free_device(devices[i]);
		memmove(&devices[i], &devices[i + 1], (size_t)(ndevices - i - 1) * sizeof(*devices));
		ndevices--;
		return;
	}
}

static int
metadata_property(void *, uint32_t subject, const char *key, const char *,
                  const char *value)
{
	if (subject == PW_ID_CORE && key && !strcmp(key, in_use_key[kind])) {
		free(in_use);
		in_use = json_name(value);
		notify();
	}

	return 0;
}

static void
core_done(void *, uint32_t id, int seq)
{
	if (id == PW_ID_CORE && seq == pw.seq)
		pw_main_loop_quit(pw.loop);
}

static void
core_error(void *, uint32_t id, int, int res, const char *message)
{
	if (id != PW_ID_CORE)
		return;

	/* EPIPE: PipeWire went away, which the caller reports */
	if (res != -EPIPE)
		warn("pipewire: %s (%s)", message, spa_strerror(res));
	pw.lost = true;
	pw_main_loop_quit(pw.loop);
}

/* Waits until PipeWire has answered everything asked so far. */
static void
roundtrip(void)
{
	pw.seq = pw_core_sync(pw.core, PW_ID_CORE, pw.seq);
	pw_main_loop_run(pw.loop);

	if (pw.lost)
		die("lost the connection to PipeWire");
}

static const Device *
device_of(const Node *n)
{
	for (int i = 0; i < ndevices; i++)
		if (devices[i]->id == n->device)
			return devices[i];

	return nullptr;
}

static void
on_signal(void *, int)
{
	pw_main_loop_quit(pw.loop);
}

void
audio_connect(int k)
{
	kind = k;

	pw_init(nullptr, nullptr);
	if (!(pw.loop = pw_main_loop_new(nullptr)))
		die("cannot create a PipeWire main loop");
	if (!(pw.context = pw_context_new(pw_main_loop_get_loop(pw.loop), nullptr, 0)))
		die("cannot create a PipeWire context");
	if (!(pw.core = pw_context_connect(pw.context, nullptr, 0)))
		die("cannot connect to PipeWire:");
	pw_core_add_listener(pw.core, &pw.core_listener, &core_events, nullptr);

	pw.registry = pw_core_get_registry(pw.core, PW_VERSION_REGISTRY, 0);
	pw_registry_add_listener(pw.registry, &pw.registry_listener, &registry_events, nullptr);
	roundtrip();

	if (pw.metadata_id == SPA_ID_INVALID)
		die("no \"default\" metadata: is WirePlumber running?");
	pw.metadata = pw_registry_bind(pw.registry, pw.metadata_id, PW_TYPE_INTERFACE_Metadata,
	                               PW_VERSION_METADATA, 0);
	if (!pw.metadata)
		die("cannot bind the \"default\" metadata");
	pw_metadata_add_listener(pw.metadata, &pw.metadata_listener, &metadata_events, nullptr);
	roundtrip();
}

void
audio_disconnect(void)
{
	if (pw.metadata) {
		spa_hook_remove(&pw.metadata_listener);
		pw_proxy_destroy((struct pw_proxy *)pw.metadata);
	}
	for (int i = 0; i < nnodes; i++)
		free_node(nodes[i]);
	for (int i = 0; i < ndevices; i++)
		free_device(devices[i]);

	spa_hook_remove(&pw.registry_listener);
	pw_proxy_destroy((struct pw_proxy *)pw.registry);
	spa_hook_remove(&pw.core_listener);
	pw_core_disconnect(pw.core);
	pw_context_destroy(pw.context);
	pw_main_loop_destroy(pw.loop);
	pw_deinit();

	free(in_use);
}

Node **
audio_nodes(int *n)
{
	*n = nnodes;
	return nodes;
}

const char *
audio_default(void)
{
	return in_use;
}

void
audio_set_default(const char *name)
{
	char json[1024], *o = json;

	o += snprintf(json, sizeof(json), "{ \"name\": \"");
	for (const char *p = name; *p && o < json + sizeof(json) - 8; p++) {
		if (*p == '"' || *p == '\\')
			*o++ = '\\';
		*o++ = *p;
	}
	strcpy(o, "\" }");

	pw_metadata_set_property(pw.metadata, PW_ID_CORE, chosen_key[kind], "Spa:String:JSON", json);
	roundtrip();
}

const char *
audio_icon(const Node *n)
{
	static const struct { const char *form_factor, *icon; } forms[] = {
		{ "headphone",  "audio-headphones" },
		{ "headset",    "audio-headset" },
		{ "hands-free", "audio-headset" },
		{ "speaker",    "audio-speakers" },
		{ "microphone", "audio-input-microphone" },
		{ "webcam",     "camera-web" },
		{ "tv",         "video-display" },
		{ "computer",   "computer" },
	};
	const Device *d = device_of(n);
	const char *ff = n->form_factor;

	if (glob_match("*hdmi*", n->name) || glob_match("*displayport*", n->name))
		return "video-display";

	if (n->icon)
		return n->icon;
	if (d && d->icon)
		return d->icon;

	if (!ff && d)
		ff = d->form_factor;
	for (size_t i = 0; ff && i < LENGTH(forms); i++)
		if (!strcmp(ff, forms[i].form_factor))
			return forms[i].icon;

	if (d && d->bus && !strcmp(d->bus, "bluetooth"))
		return "bluetooth";

	return kind == KIND_INPUT ? "audio-input-microphone" : "audio-speakers";
}

int
audio_watch(void (*changed)(void))
{
	struct pw_loop *loop = pw_main_loop_get_loop(pw.loop);

	pw_loop_add_signal(loop, SIGINT, on_signal, nullptr);
	pw_loop_add_signal(loop, SIGTERM, on_signal, nullptr);

	pw.changed = changed;
	pw.watching = true;
	changed();
	pw_main_loop_run(pw.loop);
	pw.watching = false;

	return pw.lost;
}
