---
title: AirPlay, Spotify and Home Assistant
summary: Play from your phone's apps, and control HuygenSync from your home automation.
areas: settings/receivers, settings/mqtt
order: 14
---
## AirPlay and Spotify Connect

Once installed, an AirPlay receiver and a Spotify Connect receiver play into HuygenSync: pick "HuygenSync" in your phone's AirPlay or Spotify menu, and every speaker in the group plays it. They are separate programs that you install yourself; Settings, Receivers shows whether each is there and what it is playing.

## Home Assistant

HuygenSync can appear in Home Assistant through an MQTT broker: volume, night mode, scenes and what plays become things you can use in automations. It is off until you give it your broker's address in Settings, Home Assistant, which then shows whether it is connected.

Both are off by default and stay on your home network.
