// A speaker's kind as a small glyph in a glass orb: Bluetooth, HDMI, the headphone jack, or a pair of
// speakers for anything else.
export function SpeakerIcon({ kind }: { kind?: string }) {
  const d =
    kind === "bluetooth"
      ? "M8 3h8a3 3 0 0 1 3 3v12a3 3 0 0 1-3 3H8a3 3 0 0 1-3-3V6a3 3 0 0 1 3-3zM12 11.5a3 3 0 1 0 0 6 3 3 0 0 0 0-6zM12 7h.01"
      : kind === "hdmi"
        ? "M5 5h14a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V7a2 2 0 0 1 2-2zM9 20h6"
        : kind === "jack"
          ? "M4 16v-4a8 8 0 0 1 16 0v4M4 15h3v5H5a1 1 0 0 1-1-1zM20 15h-3v5h2a1 1 0 0 0 1-1z"
          : "M4 6h5v12H4zM15 6h5v12h-5zM6.5 14h.01M17.5 14h.01M6.5 9h.01M17.5 9h.01";
  return (
    <span className="g-orb g-thin" aria-hidden="true">
      <svg
        width="17"
        height="17"
        viewBox="0 0 24 24"
        fill="none"
        stroke="currentColor"
        strokeWidth="1.8"
        strokeLinecap="round"
        strokeLinejoin="round"
      >
        <path d={d} />
      </svg>
    </span>
  );
}
