// The command bar in the header ("Search, or tell HuygenSync what to do"): type an area's name to go
// there, or an API method with its parameters (as the terminal's ':' and huysyncctl take them) to run it:
//   group.night_mode on=true      output.mute id=spk0 muted=true      zone.create name=patio
// Values are read as JSON when they parse (numbers, true, false, quoted strings, arrays), else as text.
// Suggestions come from the daemon's own list of methods (api.schema), so every method is reachable.
// On a page that searches (Speakers, Settings: usePageSearch in nav.tsx) the bar is that page's search
// too: it says so in its placeholder, the page follows every keystroke, and the page's matches come first.
// The suggestions are a listbox: arrows move through them, Enter takes one, Escape clears.
import { useEffect, useId, useMemo, useState } from "react";

import { useHuysync } from "../api/HuysyncContext";
import type { PageSearch } from "./nav";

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

interface Hit {
  kind: "page" | "help" | "area" | "method";
  key: string;
  label: string;
  about: string;
  run(): void;
}

export function CommandBar({
  areas,
  go,
  page,
  manual,
}: {
  areas: Area[];
  go: (area: string) => void;
  page?: PageSearch | null;
  /** The manual's topics: "help speakers" (or "? speakers") lists them first; any query also finds a few. */
  manual?: { find: (q: string) => { id: string; title: string; about: string }[]; open: (id: string) => void };
}) {
  const { call, act } = useHuysync();
  const [text, setText] = useState("");
  const [active, setActive] = useState(0);
  const [open, setOpen] = useState(false);
  const list = useId();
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
  // A new page starts with an empty bar (its search is its own), and can empty it from its own "Clear".
  useEffect(() => {
    setText("");
    page?.attach?.(() => {
      setText("");
      page.onQuery("");
    });
  }, [page]);
  const type = (t: string) => {
    setText(t);
    setActive(0);
    setOpen(true);
    page?.onQuery(t);
  };
  const clear = () => type("");
  const q = text.trim().toLowerCase();
  const hits = useMemo((): Hit[] => {
    if (!q) return [];
    const p: Hit[] = (page?.suggest(q) ?? []).slice(0, 5).map((x) => ({
      kind: "page",
      key: x.key,
      label: x.label,
      about: x.about,
      run: () => {
        x.pick();
        setOpen(false);
      },
    }));
    const asking = /^(help|\?)(\s|$)/.exec(q);
    const helpQuery = asking ? q.slice(asking[0].length).trim() : q;
    const h: Hit[] = manual
      ? (helpQuery ? manual.find(helpQuery) : manual.find("getting started"))
          .slice(0, asking ? 6 : 2)
          .map((x) => ({
            kind: "help" as const,
            key: x.id,
            label: x.title,
            about: x.about,
            run: () => {
              manual.open(x.id);
              clear();
            },
          }))
      : [];
    const a: Hit[] = areas
      .filter((x) => x.label.toLowerCase().includes(q))
      .map((x) => ({
        kind: "area",
        key: x.value,
        label: x.label,
        about: "Go there",
        run: () => {
          go(x.value);
          clear();
        },
      }));
    const m: Hit[] = methods
      .filter(
        (x) =>
          x.name.includes(q.split(/\s+/)[0] ?? "") ||
          x.about.toLowerCase().includes(q),
      )
      .slice(0, 6)
      .map((x) => ({
        kind: "method",
        key: x.name,
        label: x.name,
        about: x.about,
        run: () => type(`${x.name} `),
      }));
    return (asking ? [...h, ...p, ...a, ...m] : [...p, ...a, ...h, ...m]).slice(0, 9);
    // `type` and `clear` only set state; `go` and `page` are what can change.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [q, areas, methods, page, go, manual]);

  const run = async () => {
    const area = areas.find(
      (x) => x.label.toLowerCase() === q || x.value === q,
    );
    if (area) {
      go(area.value);
      clear();
      return;
    }
    const c = parseCommand(text);
    if (!c) {
      // Not an area nor a call: take the suggestion the arrows are on (a speaker, say).
      hits[active]?.run();
      return;
    }
    const r = await act(
      c.method as never,
      c.params as never,
      `${c.method}: done`,
    );
    if (r !== null) clear();
  };

  const shown = open && hits.length > 0;
  const firstOf = (k: Hit["kind"]) => hits.findIndex((h) => h.kind === k);
  const placeholder = page?.placeholder ?? "Search, or tell HuygenSync what to do";
  return (
    <div className="g-cmd-wrap" data-searching={page ? page.group : undefined}>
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
          placeholder={placeholder}
          aria-label={placeholder}
          role="combobox"
          aria-expanded={shown}
          aria-controls={list}
          aria-activedescendant={shown ? `${list}-${active}` : undefined}
          aria-autocomplete="list"
          data-testid="command-bar"
          onChange={(e) => type(e.target.value)}
          onFocus={() => setOpen(true)}
          onBlur={() => setTimeout(() => setOpen(false), 120)}
          onKeyDown={(e) => {
            if (e.key === "ArrowDown" && hits.length) {
              e.preventDefault();
              setActive((a) => (a + 1) % hits.length);
            } else if (e.key === "ArrowUp" && hits.length) {
              e.preventDefault();
              setActive((a) => (a - 1 + hits.length) % hits.length);
            } else if (e.key === "Enter") {
              void run();
            } else if (e.key === "Escape") {
              clear();
              setOpen(false);
            }
          }}
        />
        {text && (
          <button type="button" className="g-cmd-clear" aria-label="Clear" onClick={clear}>
            <svg width="12" height="12" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2.2" strokeLinecap="round" aria-hidden="true">
              <path d="M6 6l12 12M18 6 6 18" />
            </svg>
          </button>
        )}
      </label>
      {shown && (
        <ul className="g-cmd-list" role="listbox" id={list} aria-label="Suggestions">
          {hits.map((h, i) => (
            <li
              key={`${h.kind}-${h.key}`}
              role="presentation"
              data-group={
                i === firstOf(h.kind)
                  ? h.kind === "page"
                    ? page?.group
                    : h.kind === "help"
                      ? "Manual"
                      : h.kind === "area"
                        ? "Go to"
                        : "Do"
                  : undefined
              }
            >
              <button
                type="button"
                role="option"
                id={`${list}-${i}`}
                aria-selected={i === active}
                tabIndex={-1}
                onMouseDown={(e) => e.preventDefault()}
                onMouseEnter={() => setActive(i)}
                onClick={() => h.run()}
              >
                <span className={h.kind === "method" ? "g-cmd-name" : "g-cmd-title"}>{h.label}</span>
                <span className="g-cmd-about">{h.about}</span>
              </button>
            </li>
          ))}
        </ul>
      )}
    </div>
  );
}
