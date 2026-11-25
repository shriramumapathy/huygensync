---
title: The phone remote and guests
summary: The remote listener, its certificate authority, pairing, guest grants and guest speakers.
areas: settings/remote
order: 4
---
:::figure guests Up to eight phones, each with a link of its own.:::

## The remote listener

`--remote [PORT]` (or `remote = true` under `[api]`) serves the interface to the home network, off by default. Phones use HTTPS with a certificate from the daemon's own certificate authority, made on first use: a phone trusts it once through the setup page, and the page shows its fingerprint to compare.

## Pairing a phone

`remote.pair` makes a one-time code of eight characters, valid for five minutes. A phone that presents it gets a device grant: the whole interface, without the computer-only actions (pairing, inviting, configuration).

```sh
huysyncctl remote          # where it listens, the paired devices
huysyncctl remote pair
huysyncctl remote revoke ID
```

## Guest grants

`remote.invite` makes a link that is a key, for 0 to 48 hours (0: until revoked):

- `kind: listener` with an output: the guest may change that output's volume and nothing else.
- `kind: speaker`: the guest's browser becomes an output, `guest:<id>`, up to eight at a time. It plays the group's sound through Web Audio, reports which frame it played and when on the computer's clock, and is kept in sync like any output, its delay-locked loop following the phone's clock.

Revoking a grant disconnects whatever uses it.

API: `remote.status`, `remote.pair`, `remote.invite`, `remote.revoke`.
