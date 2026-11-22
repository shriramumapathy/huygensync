// The command bar in the header ("Search, or tell HuygenSync what to do"): type an area's name to go
// there, or an API method with its parameters (as the terminal's ':' and huysyncctl take them) to run it:
//   group.night_mode on=true      output.mute id=spk0 muted=true      zone.create name=patio
// Values are read as JSON when they parse (numbers, true, false, quoted strings, arrays), else as text.
// Suggestions come from the daemon's own list of methods (api.schema), so every method is reachable.
import { useEffect, useMemo, useState } from "react";

import { useHuysync } from "../api/HuysyncContext";

export interface Area {
  value: string;
  label: string;
}

/** "method a=1 b=x" -> { method, params }; null when it is not a call. Pure, for the tests. */
export function parseCommand(
  text: string,
): { method: string; params: Record<string, unknown> } | null {
  const words = text.trim().match(/(?:[^\s"]+|"[^"]*")+/g) ?? [];
  const [method, ...rest] = words;
  if (!method || !/^[a-z_]+\.[a-z_]+$/.test(method)) return null;
  const params: Record<string, unknown> = {};
  for (const w of rest) {
    const eq = w.indexOf("=");
    if (eq <= 0) return null;
    const key = w.slice(0, eq);
    const raw = w.slice(eq + 1);
    try {
      params[key] = JSON.parse(raw);
    } catch {
      params[key] = raw;
    }
  }
  return { method, params };
}

export function CommandBar({
  areas,
  go,
}: {
  areas: Area[];
  go: (area: string) => void;
}) {
  const { call, act } = useHuysync();
  const [text, setText] = useState("");
  const [methods, setMethods] = useState<{ name: string; about: string }[]>([]);
  useEffect(() => {
    call("api.schema", {})
      .then((s) => {
        const list =
          (s as { methods?: { name: string; summary?: string }[] }).methods ??
          [];
        setMethods(list.map((m) => ({ name: m.name, about: m.summary ?? "" })));
      })
      .catch(() => setMethods([]));
  }, [call]);
  const q = text.trim().toLowerCase();
  const hits = useMemo(() => {
    if (!q) return [];
    const a = areas
      .filter((x) => x.label.toLowerCase().includes(q))
      .map((x) => ({
        kind: "area" as const,
        key: x.value,
        label: x.label,
        about: "Go there",
      }));
    const m = methods
      .filter(
        (x) =>
          x.name.includes(q.split(/\s+/)[0] ?? "") ||
          x.about.toLowerCase().includes(q),
      )
      .slice(0, 6)
      .map((x) => ({
        kind: "method" as const,
        key: x.name,
        label: x.name,
        about: x.about,
      }));
    return [...a, ...m].slice(0, 8);
  }, [q, areas, methods]);

  const run = async () => {
    const area = areas.find(
      (x) => x.label.toLowerCase() === q || x.value === q,
    );
    if (area) {
      go(area.value);
      setText("");
      return;
    }
    const c = parseCommand(text);
    if (!c) return;
    const r = await act(
      c.method as never,
      c.params as never,
      `${c.method}: done`,
    );
    if (r !== null) setText("");
  };

  return (
    <div className="g-cmd-wrap">
      <label className="g-cmd">
        <svg
          width="16"
          height="16"
          viewBox="0 0 24 24"
          fill="none"
          stroke="currentColor"
          strokeWidth="2"
          strokeLinecap="round"
          aria-hidden="true"
        >
          <circle cx="11" cy="11" r="6.5" />
          <path d="m20 20-4.2-4.2" />
        </svg>
        <input
          type="text"
          value={text}
          placeholder="Search, or tell HuygenSync what to do"
          aria-label="Search, or tell HuygenSync what to do"
          data-testid="command-bar"
          onChange={(e) => setText(e.target.value)}
          onKeyDown={(e) => {
            if (e.key === "Enter") void run();
            if (e.key === "Escape") setText("");
          }}
        />
      </label>
      {hits.length > 0 && (
        <ul className="g-cmd-list" role="listbox" aria-label="Suggestions">
          {hits.map((h) => (
            <li key={`${h.kind}-${h.key}`}>
              <button
                type="button"
                onClick={() => {
                  if (h.kind === "area") {
                    go(h.key);
                    setText("");
                  } else {
                    setText(`${h.key} `);
                  }
                }}
              >
                <span className="g-cmd-name">{h.label}</span>
                <span className="g-cmd-about">{h.about}</span>
              </button>
            </li>
          ))}
        </ul>
      )}
    </div>
  );
}
