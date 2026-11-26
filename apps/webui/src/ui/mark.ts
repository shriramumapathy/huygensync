// The HuygenSync mark, drawn once for every place it appears: the sidebar (BrandMark), the favicons, the
// brand files in docs/brand and the desktop icon (scripts/gen-brand.mjs writes those). It is an H: two
// pendulums hanging from their pivots, and a crossbar of two waves crossing (the beam that let Huygens'
// clocks feel each other's swing). The bobs are speakers, with a cone ring and a dust cap.
//
// The motion: the two pendulums start out of step, the crossbar carries their pull on each other, and they
// fall into step within two swings, sending out a ring of sound as they lock; after that they swing together
// and the waves breathe. The phase gap follows the exact solution for two coupled oscillators of the same
// frequency (Kuramoto): tan(gap/2) shrinks as e^(-K t). The frames are computed here and played by SVG
// animation, so nothing runs per frame in JavaScript.
//
// Plain TypeScript with no imports, so scripts/gen-brand.mjs can import it under Node's type stripping.

export interface MarkNode {
  tag: string;
  attrs: Record<string, string | number>;
  children?: MarkNode[];
}

export interface MarkColors {
  ink: string; // rods, pivots, the white crossbar wave
  accent: string; // bobs, the accent wave, the rings
}

export type MarkMotion = "still" | "intro" | "loop";

export interface MarkOptions {
  colors: MarkColors;
  motion: MarkMotion;
}

const PIVOTS = [18, 46] as const;
const PIVOT_Y = 8;
const BOB_Y = 47;
const BOB_R = 8.2;
const BEAM_Y = 25;

export const PERIOD_S = 2.6;
export const INTRO_S = 2 * PERIOD_S; // two swings: the gap is under 0.01 rad by then
const AMPLITUDE_DEG = 7; // with the pivots 28 apart, the bobs pass clear of each other out of step
const COUPLING = 1.3; // K, per second
const GAP0 = 2.4; // rad: nearly opposite at the start
const OMEGA = (2 * Math.PI) / PERIOD_S;
const FPS = 24;

/** The phase gap between the two pendulums at t seconds into the intro (radians). */
export function phaseGap(t: number): number {
  if (t >= INTRO_S) return 0;
  return 2 * Math.atan(Math.tan(GAP0 / 2) * Math.exp(-COUPLING * t));
}

export interface Pose {
  left: number; // degrees
  right: number;
  beam: [number, number, number, number]; // the crossbar's ends, where it meets each rod
  echo: number; // the accent wave's height, -1 to 1 and a little over while they pull
}

/** Where everything is at t seconds (the intro, then the loop: t past INTRO_S keeps swinging in step). */
export function pose(t: number): Pose {
  const gap = phaseGap(t);
  const mean = OMEGA * t;
  const left = AMPLITUDE_DEG * Math.sin(mean + gap / 2);
  const right = AMPLITUDE_DEG * Math.sin(mean - gap / 2);
  const end = (x: number, deg: number) => {
    const a = (deg * Math.PI) / 180;
    // Positive rotation in SVG turns clockwise, so the rod's lower part moves left.
    return [x - (BEAM_Y - PIVOT_Y) * Math.sin(a), PIVOT_Y + (BEAM_Y - PIVOT_Y) * Math.cos(a)] as const;
  };
  const [lx, ly] = end(PIVOTS[0], left);
  const [rx, ry] = end(PIVOTS[1], right);
  const echo = Math.cos(mean) * (1 + 0.6 * Math.sin(gap));
  return { left, right, beam: [lx, ly, rx, ry], echo };
}

const f = (n: number) => (Math.abs(n) < 0.005 ? "0" : n.toFixed(2));

/** Sampled poses from `from` for `seconds` (the last sample lands on the end exactly). */
export function frames(from: number, seconds: number): Pose[] {
  const n = Math.round(seconds * FPS);
  return Array.from({ length: n + 1 }, (_, i) => pose(from + (seconds * i) / n));
}

function rotation(values: string[], timing: Record<string, string>): MarkNode {
  return {
    tag: "animateTransform",
    attrs: { attributeName: "transform", type: "rotate", values: values.join(";"), ...timing },
  };
}

// One full wave between the crossbar's ends, `h` high: Q then T, the same commands in every frame, so the
// animation can move between frames.
function wavePath([x1, y1, x2, y2]: Pose["beam"], h: number): string {
  const mx = (x1 + x2) / 2;
  const my = (y1 + y2) / 2;
  return `M${f(x1)} ${f(y1)}Q${f((x1 + mx) / 2)} ${f((y1 + my) / 2 - h)} ${f(mx)} ${f(my)}T${f(x2)} ${f(y2)}`;
}

/** The mark as a tree of SVG elements on a 64-unit square. */
export function markTree(o: MarkOptions): MarkNode {
  // Each outermost <svg> keeps its own timeline from when it is shown, so the loop begins at a fixed time.
  const loopBegin = o.motion === "intro" ? `${INTRO_S}s` : "0s";
  const timings: { poses: Pose[]; timing: Record<string, string> }[] = [];
  if (o.motion === "intro") timings.push({ poses: frames(0, INTRO_S), timing: { begin: "0s", dur: `${INTRO_S}s` } });
  if (o.motion !== "still") {
    timings.push({
      poses: frames(INTRO_S, PERIOD_S),
      timing: { begin: loopBegin, dur: `${PERIOD_S}s`, repeatCount: "indefinite" },
    });
  }
  const swing = (pick: (p: Pose) => string) => timings.map(({ poses, timing }) => rotation(poses.map(pick), timing));

  const ring: MarkNode[] =
    o.motion === "still"
      ? []
      : [
          {
            tag: "circle",
            attrs: { r: BOB_R, fill: "none", stroke: o.colors.accent, "stroke-width": 1.6, "stroke-opacity": 0 },
            children: [
              {
                tag: "animate",
                attrs: {
                  attributeName: "r",
                  values: `${BOB_R};${BOB_R + 9};${BOB_R + 9}`,
                  keyTimes: "0;.4;1",
                  begin: loopBegin,
                  dur: `${INTRO_S}s`,
                  repeatCount: "indefinite",
                },
              },
              {
                tag: "animate",
                attrs: {
                  attributeName: "stroke-opacity",
                  values: ".6;0;0",
                  keyTimes: "0;.4;1",
                  begin: loopBegin,
                  dur: `${INTRO_S}s`,
                  repeatCount: "indefinite",
                },
              },
            ],
          },
        ];

  const pendulum = (x: number, side: "left" | "right"): MarkNode => ({
    tag: "g",
    attrs: {},
    children: [
      {
        tag: "g",
        attrs: {},
        children: [
          ...swing((p) => `${f(p[side])} ${x} ${PIVOT_Y}`),
          {
            tag: "path",
            // Tapered: heavy at the pivot, light where it meets the bob.
            attrs: {
              d: `M${x - 2.3} ${PIVOT_Y}L${x + 2.3} ${PIVOT_Y}L${x + 1.2} ${BOB_Y - BOB_R + 1}L${x - 1.2} ${BOB_Y - BOB_R + 1}Z`,
              fill: o.colors.ink,
            },
          },
          {
            tag: "g",
            attrs: { transform: `translate(${x} ${BOB_Y})` },
            children: [
              ...ring,
              { tag: "circle", attrs: { r: BOB_R, fill: o.colors.accent } },
              // The cone and its dust cap: a speaker, seen from the front.
              {
                tag: "circle",
                attrs: { r: 5.3, fill: "none", stroke: "#000", "stroke-opacity": 0.26, "stroke-width": 1.7 },
              },
              { tag: "circle", attrs: { r: 2, fill: "#000", "fill-opacity": 0.3 } },
            ],
          },
        ],
      },
      { tag: "circle", attrs: { cx: x, cy: PIVOT_Y, r: 3.2, fill: o.colors.ink } },
    ],
  });

  const rest = pose(0);
  rest.beam = [PIVOTS[0], BEAM_Y, PIVOTS[1], BEAM_Y];
  const morph = (pick: (p: Pose) => string) =>
    timings.map(({ poses, timing }): MarkNode => ({
      tag: "animate",
      attrs: { attributeName: "d", values: poses.map(pick).join(";"), ...timing },
    }));
  const H = 6.5;
  const beam: MarkNode[] = [
    {
      tag: "path",
      attrs: {
        d: wavePath(rest.beam, -H),
        fill: "none",
        stroke: o.colors.accent,
        "stroke-width": 2.2,
        "stroke-linecap": "round",
      },
      children: morph((p) => wavePath(p.beam, -H * p.echo)),
    },
    {
      tag: "path",
      attrs: { d: wavePath(rest.beam, H), fill: "none", stroke: o.colors.ink, "stroke-width": 3.4, "stroke-linecap": "round" },
      children: morph((p) => wavePath(p.beam, H)),
    },
  ];

  return {
    tag: "svg",
    attrs: { xmlns: "http://www.w3.org/2000/svg", viewBox: "0 0 64 64" },
    children: [...beam, ...PIVOTS.map((x, i) => pendulum(x, i === 0 ? "left" : "right"))],
  };
}

/** The tree as SVG text (for the brand files; the web UI renders the tree as elements). */
export function markText(node: MarkNode, extra: MarkNode[] = []): string {
  const attrs = Object.entries(node.attrs)
    .map(([k, v]) => ` ${k}="${String(v)}"`)
    .join("");
  const kids = [...extra, ...(node.children ?? [])].map((c) => markText(c)).join("");
  return kids ? `<${node.tag}${attrs}>${kids}</${node.tag}>` : `<${node.tag}${attrs}/>`;
}
