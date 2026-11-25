// A QR code drawn as SVG squares (no markup from strings), on a white tile with a quiet zone, so any phone
// camera reads it in either theme.
import qrcode from "qrcode-generator";
import { useMemo } from "react";

export function Qr({ text, size = 200, label = "QR code" }: { text: string; size?: number; label?: string }) {
  const cells = useMemo(() => {
    const q = qrcode(0, "M");
    q.addData(text);
    q.make();
    const n = q.getModuleCount();
    const dark: { x: number; y: number }[] = [];
    for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) if (q.isDark(y, x)) dark.push({ x, y });
    return { n, dark };
  }, [text]);
  const box = cells.n + 8;
  return (
    <svg className="g-qr" viewBox={`-4 -4 ${box} ${box}`} width={size} height={size} role="img" aria-label={label}>
      <rect x="-4" y="-4" width={box} height={box} rx="3" fill="#ffffff" />
      {cells.dark.map((c) => (
        <rect key={`${c.x}-${c.y}`} x={c.x} y={c.y} width={1.02} height={1.02} fill="#0b0d12" />
      ))}
    </svg>
  );
}
