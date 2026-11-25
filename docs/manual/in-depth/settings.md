---
title: Configuration
summary: Group settings, latency modes, quality, profiles, the doctor and the config file.
areas: settings, settings/appearance, settings/group, settings/engine, settings/profiles, settings/health, settings/config
order: 13
---
## The group

`[group]` holds the kind (speakers or earphones), `auto_calibrate`, `auto_join`, `codec_policy` and `self_heal`.

```sh
huysyncctl group kind earphones
huysyncctl group auto-calibrate off
huysyncctl group auto-join on
```

## Latency modes and quality

The latency mode sets the group latency's host part: `low`, `balanced`, `safe`, or `custom MS`. Now: {live:mode}. Quality sets each output's resampler: `fast`, `balanced`, `best`.

```sh
huysyncctl latency-mode balanced
huysyncctl latency-mode custom 250
huysyncctl quality best
```

## Profiles

A profile is the group's members with their settings (gain, equalizer, trim, role), the volume, the group equalizer and the latency mode. Loading one replaces the group: members are found and opened off the control thread, one reply when the last has joined, and members not present now join when they appear.

```sh
huysyncctl profile save "Living room"
huysyncctl profile load "Living room"
huysyncctl profile list
```

## The doctor

`huysyncctl doctor` checks the installation and the running daemon: the socket, BlueALSA and its codecs, the outputs held, permissions, real-time priority, the configuration. Each finding has a fix.

## The file

Settings are kept in `$XDG_CONFIG_HOME/huysync/config.toml`; state in `$XDG_STATE_HOME/huysync`. `config get` and `config set section.key=value` read and change it with validation; the web interface's Configuration section edits every key with its own control, checks ranges before sending, and says which keys wait for the next start (`[api]`, `[controller]`, `[ownership]`, `[mqtt]`, the lip-sync trim; `[group]` and the engine's latency and resampler apply at once).

API: `group.configure`, `engine.set_latency_mode`, `engine.set_resampler_quality`, `group.save_profile`, `group.load_profile`, `group.list_profiles`, `system.doctor`, `config.get`, `config.set`.
