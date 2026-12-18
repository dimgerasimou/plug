# plug

`plug` is a single program that picks the default audio output/input using
`pipewire`. Choose from a menu, flip to the next one with a key, or show
the one in use in your bar.

```
$ plug list
* alsa_output.usb-Creative_GS3-00.analog-stereo	Speakers
  bluez_output.AC_80_0A_00_00_00.1	WH-1000XM4
- alsa_output.pci-0000_01_00.1.hdmi-stereo	HDMI display
```

`*` is the one in use, `-` a hidden one.

When the output changes, whatever is playing moves to it, except streams you
pinned to a device yourself (in `pavucontrol`, for example).

## Usage

```
plug                  # choose an output from a menu
plug -i               # the same for inputs
plug next             # the next output, wrapping around
plug prev
plug set Speakers     # by label or by name from `plug list`
plug list
plug watch            # follow the one in use, e.g. for a bar
```

Every command takes `-i` for inputs. Arguments after `--` go to the menu,
for example `plug -- --anchor top`.

## Configuration

Optional, in `~/.config/plug/config.ini` (`$XDG_CONFIG_HOME/plug/config.ini`).

Here is a sample config:
```ini
[menu]
command = fuzzel --dmenu --placeholder="Select default audio $PLUG_KIND"
mark = "● "

[hide]
name = *HiFi__HDMI?__sink
name = easyeffects_sink

[order]
name = *Sound_Blaster_GS3_*
name = *HiFi__Headphones__sink

[rename]
*Sound_Blaster_GS3_* = Sound Blaster GS3
*HiFi__Speaker__sink = Laptop Speakers

[icon]
*HiFi__Headphones__sink = audio-headphones

[input.rename]
*Sound_Blaster_GS3_* = Sound Blaster GS3 Mic
```

- **[hide]** leaves devices out of the menu and out of next and prev. The
  one in use always shows.
- **[order]** puts devices first, in the order of the lines. next and prev
  follow the same order.
- **[rename]** sets the label used everywhere: the menu, the notification,
  `plug list` and `plug watch`.
- **[icon]** sets the icon, when the one plug picks is wrong.
- The same sections with `input.` in front are for inputs.

`[hide]` and `[order]` match `name =` or `description =` (the label after
renaming). `[rename]` and `[icon]` match the name. Patterns are shell globs
and ignore case. Comments are whole lines starting with `#`.

The menu and `[on_change]` commands get `PLUG_KIND` (`output` or `input`),
and `[on_change]` also gets `PLUG_NAME`, `PLUG_DESCRIPTION` and `PLUG_ICON`.

## Waybar

`plug watch` prints a line each time the device in use changes:

```jsonc
"custom/audio": {
    "exec": "plug watch",
    "return-type": "json",
    "restart-interval": 5,
    "format": "{icon} {text}",
    "format-icons": { "audio-headphones": "󰋋", "default": "󰓃" },
    "on-click": "plug",
    "on-scroll-up": "plug prev",
    "on-scroll-down": "plug next"
}
```

The icon name is in `alt`, and the lines also carry `name`, `description`
and `icon` for other bars.

## Build & install

```sh
make
sudo make install          # PREFIX=/usr/local
```

Needs `libpipewire-0.3`, and WirePlumber running.

## License

GPL-3.0-or-later, see LICENSE.
