# UI audit

How the web UI was checked before the owner's review (U16), what was found, and what was done about it.
Run it again with `npm run audit` (and `npm run perf`) in `apps/webui`; both start the simulated daemon.

## What is checked

`e2e/audit.mjs` puts three simulated speakers in the group and opens all six screens (Home, Speakers, Sound,
Room, Tune by ear, Settings) at 13 sizes in both themes: 156 pages.

- **Sizes:** 360 × 740 and 390 × 844 phones; a 768 × 1024 tablet (all three with touch); 1024 × 768,
  1280 × 720, 1366 × 768, 1920 × 1080, 2560 × 1440, 3440 × 1440 and 3840 × 2160; and 1920 × 1080 at
  50 %, 150 % and 200 % browser zoom.
- **Automatic checks on every page:**
  - no sideways scroll;
  - nothing visible past the window's edge (outside a box that scrolls);
  - text contrast of at least 4.5 : 1 (3 : 1 for large text), measured against the background behind it;
  - the browser's own scrollbar hidden;
  - on touch screens, every control at least 32 px in both directions.
- **By eye:** a screenshot of every page.

The browser run (`e2e/run.mjs`, part of the gate) also checks:
- Room's figures sit under their headings (to 1 px);
- the header turns opaque when the page scrolls;
- a trim past the old ±50 ms limit reaches the daemon;
- the latency map zooms from ±20 ms down to ±2 ms and out to ±2 s;
- the Settings rail opens the section it names;
- the browser's own scrollbar is hidden.

`e2e/perf.mjs` scrolls Settings (every section open), Speakers and Home with the CPU slowed four times (a
stand-in for an older laptop) and records every frame's time.

## Findings and what was done

| Found | Where | Done |
|---|---|---|
| Lag and Spread did not sit under their headings | Room, every size | The table is one grid with each row a subgrid of it: 0.0 px apart now (checked in the browser run) |
| Text showed through under the title when Settings scrolled | Settings | The header's bar turns opaque and frosted as the title shrinks (checked) |
| 36 controls under 32 px on touch screens (sliders 22 px tall, chips, segmented controls, zoom buttons, table headings) | phones and tablet | On touch (`pointer: coarse`) every control is at least 40 px, the main buttons 44 px, sliders have a 40 px hit area and a larger thumb; the mouse layout is unchanged. Rerun: none |
| Contrast of the sidebar's items read as 1.07 : 1 on a few pages | dark, various sizes | A measuring artefact: read while colours were still transitioning. The audit now measures with reduced motion (no transitions); none on rerun |
| The latency map's tick labels ran into each other ("-1510 ms-5") | Tune, 360 px | On a narrow lane only the major ticks are labelled |
| Speaker names cut to "Sim…" on the latency map | Tune, phones | Kept (the lane is narrow), with the whole name as a tooltip |
| At 3840 × 2160 with no system scaling everything was tiny | every screen | On 4K-sized windows (≥ 3200 × 1800 CSS px) the whole app scales by 1.5; ultrawides stay as they are |
| A page change froze the page in a headless browser | every screen | View Transitions dropped for plain CSS (the page rises in, the sidebar's pill slides): while a View Transition waits for its first frame the browser holds back rendering and input |
| A 0 dB detent swallowed arrow-key steps on the volume | Home | Detents only catch a dragging pointer |

## Scrolling (e2e/perf.mjs, Settings with every section open, 1366 × 768)

| | median frame | 95th percentile | frames over 20 ms |
|---|---|---|---|
| Before, drawn in software (headless, no GPU) | 68 ms | 78 ms | all |
| Blur off cards and the sidebar, software | 19.6 ms | 27.6 ms | 17 of 38 |
| With the GPU, as a desktop browser draws | 16.7 ms | 19.9 ms | 1 of 38 |
| With the GPU, CPU slowed 4 × | 16.1 ms | 26.0 ms | 8 of 38 |
| U17 (drawn scrollbar, guests, manual), GPU, CPU slowed 4 ×, four runs | 17-21 ms | 26-38 ms | 16-38 of 38-88 |
| The same with the drawn scrollbar hidden, two runs | 17-19 ms | 27 ms | 17 of 38, 30 of 88 |

Every card and the sidebar had its own backdrop blur (28 and 64 px), redrawn on every frame of a scroll,
over a fixed soft gradient that a blur barely changes: removed there, kept where something moves behind
(the header's bar, the tab bar, toasts, sheets). The scrollspy now uses an IntersectionObserver instead of
measuring every section on every frame. With the GPU the page scrolls at 60 fps; slowed four times its
median frame is still at 60 fps and a fifth of the frames run over 20 ms (the plan's p95 budget of 20 ms at
4 × is not met; on the owner's i3 it needs looking at by eye). Home and Speakers were shorter than the window
with three speakers and did not scroll.

## Open

- **Speakers on a tablet** (768 px) hides the Delay column with the other narrow-screen columns; the delay
  is in the details sheet. Kept: there is not room for it beside the name and state.
- **The audit's contrast check** reads the first nearly solid background behind the text. Over translucent
  glass it falls back to the page's own colour, which is close to what is seen but not exact; the
  screenshots were looked at for those places, and nothing hard to read was seen.
- **Browser zoom** is approximated by device pixel ratio and CSS width (what zoom does to layout); the
  browser's own zoom gesture was not driven.
- **Real touch** (a finger on a phone) was not tried; touch here is the browser's emulation.
