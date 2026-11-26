# The mark

An H: two pendulums hanging from their pivots, joined by a crossbar of two waves that cross. It is
Huygens' observation in one picture: two clocks that feel each other's swing through what joins them
fall into step. The bobs are speakers, with a cone ring and a dust cap.

| File | What it is |
| --- | --- |
| `huysync-mark-dark.svg`, `huysync-mark-light.svg` | The mark at rest, for dark and light backgrounds |
| `huysync-motion-dark.svg`, `huysync-motion-light.svg` | The mark in motion: the pendulums start nearly opposite, fall into step within two swings, send out a ring of sound as they lock, then swing together |
| `../../packaging/icons/huysync.svg` | The desktop icon, on the app's dark tile (installed into the hicolor theme) |
| `../../apps/webui/public/favicon*.svg` | The browser tab's icon; its bobs take the colour of how well the speakers keep time |

The motion is two coupled oscillators of the same frequency: the gap between them shrinks as
tan(gap/2) times e^(-Kt), the exact solution for that pair. It is computed once and played as SVG
animation, so it costs nothing per frame. With reduced motion it stands still.

Every file here is generated from one drawing, `apps/webui/src/ui/mark.ts`, by
`apps/webui/scripts/gen-brand.mjs`; the web build fails when one is out of date. The tray draws the same
shape into pixels (`apps/huysync-tray/tray_icon.cpp`). Change the drawing, not the files.
