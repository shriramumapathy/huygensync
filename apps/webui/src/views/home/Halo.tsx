// The sync halo as the board draws it: a glow in the tone of the spread, a slow dotted orbit, the scale
// from -5 to +5 ms across the top, the together zone as an arc, and a bead per speaker on its own ring,
// turned by its error; beads more than 1 ms from the middle ripple. The figure in the middle is how far
// apart the speakers are. All in SVG, still when motion is reduced.
import { useAppearance } from "../../ui/ThemeProvider";
import { toneFor, type HaloModel } from "./halo";

const RINGS = [84, 72, 60, 48, 36, 24];
const SWAY = [2.6, 3.3, 4.0, 2.6, 3.3, 4.0];
// The scale's ticks: -5 to +5 ms at 75° · tanh(ms / 4) from the top.
const TICKS = [-5, -4, -2, -1, 0, 1, 2, 4, 5].map((ms) => {
  const a = ((75 * Math.tanh(ms / 4) - 90) * Math.PI) / 180;
  return {
    ms,
    x1: 100 + 90 * Math.cos(a),
    y1: 100 + 90 * Math.sin(a),
    x2: 100 + 95 * Math.cos(a),
    y2: 100 + 95 * Math.sin(a),
  };
});

export function Halo({
  model,
  size = 176,
}: {
  model: HaloModel;
  size?: number;
}) {
  const { theme } = useAppearance();
  const v = theme.vars;
  const tone = toneFor(model.spread, v.ok!, v.amber!, v.bad!);
  const glow =
    (theme.mode === "light" ? 0.2 : 0.26) + Math.min(0.2, model.spread / 40);
  const figInk = model.spread > 1.5 ? tone : "var(--g-ink)";
  return (
    <div
      className="g-halo"
      role="img"
      aria-label={model.label}
      style={{ width: size, height: size }}
    >
      <svg
        viewBox="-8 -8 216 216"
        width={size}
        height={size}
        aria-hidden="true"
        style={{ display: "block", overflow: "visible" }}
      >
        <defs>
          <radialGradient id="g-halo-glow" cx="50%" cy="50%" r="50%">
            <stop offset="0" stopColor={tone} stopOpacity={glow} />
            <stop offset=".72" stopColor={tone} stopOpacity={glow * 0.35} />
            <stop offset="1" stopColor={tone} stopOpacity="0" />
          </radialGradient>
        </defs>
        <circle cx="100" cy="100" r="104" fill="url(#g-halo-glow)" />
        {model.spread > 5 && (
          <circle
            cx="100"
            cy="100"
            r="97"
            fill="none"
            strokeWidth="2"
            stroke={tone}
          >
            <animate
              attributeName="stroke-opacity"
              values=".15;.75;.15"
              dur="1.6s"
              repeatCount="indefinite"
            />
          </circle>
        )}
        <g>
          <animateTransform
            attributeName="transform"
            type="rotate"
            from="0 100 100"
            to="360 100 100"
            dur="80s"
            repeatCount="indefinite"
          />
          <circle
            cx="100"
            cy="100"
            r="96"
            fill="none"
            stroke="currentColor"
            strokeOpacity=".12"
            strokeDasharray="1.5 6"
          />
        </g>
        {TICKS.map((t) => (
          <path
            key={t.ms}
            d={`M ${t.x1.toFixed(2)} ${t.y1.toFixed(2)} L ${t.x2.toFixed(2)} ${t.y2.toFixed(2)}`}
            stroke="currentColor"
            strokeOpacity={t.ms === 0 ? 0.55 : 0.3}
            strokeWidth={t.ms === 0 ? 1.4 : 1}
            strokeLinecap="round"
          />
        ))}
        <text
          x="11.3"
          y="59"
          textAnchor="end"
          fontSize="7.5"
          fill="currentColor"
          fillOpacity=".5"
          fontFamily="var(--g-mono)"
        >
          −5
        </text>
        <text
          x="188.7"
          y="59"
          textAnchor="start"
          fontSize="7.5"
          fill="currentColor"
          fillOpacity=".5"
          fontFamily="var(--g-mono)"
        >
          +5
        </text>
        {/* The together zone: ±1 ms. */}
        <path
          d="M 72.27 16.48 A 88 88 0 0 1 127.73 16.48"
          fill="none"
          strokeWidth="7"
          strokeLinecap="round"
          stroke={tone}
        >
          <animate
            attributeName="stroke-opacity"
            values=".28;.6;.28"
            dur="3.2s"
            repeatCount="indefinite"
          />
        </path>
        {model.beads.map((b, i) => {
          const r = RINGS[i]!;
          const y = 100 - r;
          const fill = b.busy ? "var(--g-acc)" : b.off ? tone : "var(--g-ink)";
          return (
            <g key={b.id}>
              <circle
                cx="100"
                cy="100"
                r={r}
                fill="none"
                stroke="currentColor"
                strokeOpacity=".13"
              />
              <g
                className="g-bead"
                style={{ transform: `rotate(${b.angleDeg}deg)` }}
              >
                <g>
                  <animateTransform
                    attributeName="transform"
                    type="rotate"
                    values={`-${SWAY[i]} 100 100;${SWAY[i]} 100 100;-${SWAY[i]} 100 100`}
                    dur={`${(2.3 + i * 0.55).toFixed(2)}s`}
                    begin={`-${(i * 0.83).toFixed(2)}s`}
                    repeatCount="indefinite"
                  />
                  <path
                    d={`M 100 ${y + 7} L 100 ${y + 12}`}
                    stroke="currentColor"
                    strokeOpacity=".35"
                    strokeLinecap="round"
                  />
                  {(b.off || b.busy) && (
                    <circle
                      cx="100"
                      cy={y}
                      r="7"
                      fill="none"
                      stroke={tone}
                      strokeWidth="1.5"
                    >
                      <animate
                        attributeName="r"
                        values="6;14"
                        dur="1.4s"
                        repeatCount="indefinite"
                      />
                      <animate
                        attributeName="stroke-opacity"
                        values=".9;0"
                        dur="1.4s"
                        repeatCount="indefinite"
                      />
                    </circle>
                  )}
                  <circle cx="100" cy={y} r="5.2" fill={fill} />
                </g>
              </g>
            </g>
          );
        })}
      </svg>
      <span className="g-halo-fig">
        <b style={{ color: figInk }}>{model.figure}</b>
        <span>ms apart</span>
      </span>
    </div>
  );
}
