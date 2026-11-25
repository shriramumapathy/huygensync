---
title: Lip sync
summary: Make the picture wait for the sound, so lips match words.
areas: sound/lip
order: 8
---
Speakers, Bluetooth ones most of all, play sound a little after they receive it. On a film you would see lips move before you hear the words. The fix is to hold the picture back by the same amount.

:::figure lipsync The picture waits for its sound, and both arrive together.:::

## The figure

Sound, Lip sync shows one number: **Delay video by** {live:lipsync}. The two lanes under it show why. The sound spends that long getting out of the speakers, the picture waits as long, and the two arrive at the "together" line at once.

- HuygenSync's own player, and the mpv and VLC add-ons, ask for this figure and use it by themselves.
- For any other player, press **Copy the figure** and paste it into the player's audio delay (or "audio sync") setting.

## Checking it with your phone

If lips still look early or late, play the flash-and-click test page and film it with your phone. HuygenSync reads the film and corrects the figure. You can also nudge it by hand.

:::try sound/lip Open Lip sync:::
