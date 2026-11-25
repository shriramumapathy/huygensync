---
title: When something is wrong
summary: What you notice, why it happens, and what to do.
areas: manual
order: 17
---
Start with the [Health check](#settings) in Settings: it looks for the common problems and says what to do.

| You notice | Likely why | What to do |
|---|---|---|
| A speaker sounds like an echo | Its lag is a guess, or changed when it reconnected | **Re-measure** it, or **Verify** in Room |
| One speaker is silent | It is not in this zone, or muted | Check its row on Home and its zone on Speakers |
| Bluetooth crackles | The radio is crowded | Turn on **Choose codecs automatically**, or move speakers closer |
| Other apps make no sound | HuygenSync has the outputs | Play through HuygenSync, or **Give back** in Settings, Outputs |
| Lips move before the words | The player does not know the delay | Copy the figure from [Lip sync](#lip-sync) into the player |
| A phone cannot connect | The phone remote is off, or the phone is on another network | Turn it on in Settings; use the same Wi‑Fi |
| The page says Reconnecting | HuygenSync restarted or stopped | Wait a moment; it reconnects by itself |

If a problem stays, **Diagnose** (from the terminal: `huysyncctl diagnose`) collects what a helper needs in one file.
