// The mark from the brand boards: Huygens' two pendulum clocks on one beam, swinging in step. The bobs take
// the accent. It stands still when motion is reduced (the stylesheet hides the animations).
const SWING = {
  dur: "2.6s",
  repeatCount: "indefinite",
  calcMode: "spline",
  keyTimes: "0;.5;1",
  keySplines: ".45 0 .55 1;.45 0 .55 1",
} as const;

export function BrandMark({ size = 24 }: { size?: number }) {
  return (
    <svg
      className="g-mark"
      viewBox="0 0 64 64"
      width={size}
      height={size}
      aria-hidden="true"
      style={{ display: "block", overflow: "visible" }}
    >
      <g>
        <animateTransform
          attributeName="transform"
          type="translate"
          values="-2.07 0.13;2.07 0.13;-2.07 0.13"
          {...SWING}
        />
        <path
          d="M 20 25 q 6 -6.5 12 0 t 12 0"
          fill="none"
          stroke="currentColor"
          strokeWidth="3.6"
          strokeLinecap="round"
        />
      </g>
      {[20, 44].map((x) => (
        <g key={x}>
          <g>
            <animateTransform
              attributeName="transform"
              type="rotate"
              values={`-7 ${x} 8;7 ${x} 8;-7 ${x} 8`}
              {...SWING}
            />
            <path
              d={`M ${x} 8 L ${x} 42`}
              stroke="currentColor"
              strokeWidth="4.2"
              strokeLinecap="round"
            />
            <circle cx={x} cy="48" r="8.6" fill="var(--g-acc)" />
          </g>
          <circle cx={x} cy="8" r="3.1" fill="currentColor" />
        </g>
      ))}
    </svg>
  );
}
