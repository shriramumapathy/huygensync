// The saved settings, edited as settings: each with its own control (a switch, a choice, a number with
// its unit), a line saying what it does, whether it differs from a fresh install, and whether the running
// daemon takes it now or at its next start. Edits wait in a bar at the foot that lists them, old value to
// new, until Save; a value out of range is caught before it is sent. "As the file" shows the TOML itself,
// for reading or copying. The file's names (`[api] http_port`) are there, one step away.
import { useCallback, useEffect, useId, useMemo, useState } from "react";

import { useHuysync } from "../../api/HuysyncContext";
import { fieldMeta, isChanged, readField, SECTION_ORDER, SECTIONS, showValue, toToml, type FieldMeta } from "./meta";

type Config = Record<string, Record<string, unknown> | unknown>;
type Row = { section: string; name: string; key: string; meta: FieldMeta; value: unknown };

function rowsOf(config: Config): { section: string; rows: Row[] }[] {
  const names = Object.keys(config).filter((s) => config[s] && typeof config[s] === "object" && !["shortcuts", "names"].includes(s));
  const order = [...SECTION_ORDER.filter((s) => names.includes(s)), ...names.filter((s) => !SECTION_ORDER.includes(s))];
  return order.map((section) => {
    const values = config[section] as Record<string, unknown>;
    const known = Object.keys(SECTIONS[section]?.fields ?? {});
    const keys = [...known.filter((k) => k in values), ...Object.keys(values).filter((k) => !known.includes(k))];
    return {
      section,
      rows: keys
        .filter((name) => values[name] === null || typeof values[name] !== "object")
        .map((name) => ({ section, name, key: `${section}.${name}`, meta: fieldMeta(section, name, values[name]), value: values[name] })),
    };
  });
}

function Control({ row, text, set, disabled, labelId }: { row: Row; text: string; set: (t: string) => void; disabled: boolean; labelId: string }) {
  const k = row.meta.kind;
  if (k.type === "bool") {
    const on = text === "true";
    return (
      <button
        type="button"
        role="switch"
        aria-checked={on}
        aria-labelledby={labelId}
        className="g-switch g-cfg-switch"
        disabled={disabled}
        onClick={() => set(on ? "false" : "true")}
        data-testid={`cfg-${row.key}`}
      >
        <span className="g-switch-track" aria-hidden="true">
          <span className="g-switch-knob" />
        </span>
      </button>
    );
  }
  if (k.type === "choice") {
    return (
      <div className="g-cfg-seg" role="radiogroup" aria-labelledby={labelId} data-testid={`cfg-${row.key}`}>
        {k.options.map(([v, label]) => (
          <button key={v} type="button" role="radio" aria-checked={text === v} disabled={disabled} onClick={() => set(v)}>
            {label}
          </button>
        ))}
      </div>
    );
  }
  return (
    <span className="g-cfg-input" data-unit={k.type === "number" ? k.unit : undefined}>
      <input
        aria-labelledby={labelId}
        type={k.type === "number" ? "number" : "text"}
        inputMode={k.type === "number" ? "decimal" : undefined}
        min={k.type === "number" ? k.min : undefined}
        max={k.type === "number" ? k.max : undefined}
        step={k.type === "number" ? (k.step ?? (k.integer ? 1 : "any")) : undefined}
        maxLength={k.type === "text" ? k.max : undefined}
        placeholder={k.type === "text" ? k.placeholder : k.optional ? "not set" : undefined}
        value={text}
        disabled={disabled}
        spellCheck={false}
        onChange={(e) => set(e.target.value)}
        data-testid={`cfg-${row.key}`}
      />
      {k.type === "number" && k.unit && <i aria-hidden="true">{k.unit}</i>}
    </span>
  );
}

function shown(row: Row, text: string): string {
  const k = row.meta.kind;
  if (k.type === "bool") return text === "true" ? "on" : "off";
  if (k.type === "choice") return k.options.find(([v]) => v === text)?.[1] ?? text;
  if (text === "") return k.type === "number" ? "not set" : "empty";
  return k.type === "number" && k.unit ? `${text} ${k.unit}` : text;
}

export function ConfigEditor() {
  const { call, act, computer, say } = useHuysync();
  const [config, setConfig] = useState<Config | null>(null);
  const [edits, setEdits] = useState<Record<string, string>>({});
  const [filter, setFilter] = useState("");
  const [asFile, setAsFile] = useState(false);
  const [tried, setTried] = useState(false);
  const base = useId();
  const load = useCallback(async () => {
    try {
      setConfig((await call("config.get", {})) as Config);
      setEdits({});
      setTried(false);
    } catch {
      setConfig(null);
    }
  }, [call]);
  useEffect(() => void load(), [load]);

  const sections = useMemo(() => (config ? rowsOf(config) : []), [config]);
  const all = useMemo(() => sections.flatMap((s) => s.rows), [sections]);
  const dirty = all.filter((r) => edits[r.key] !== undefined && edits[r.key] !== showValue(r.value));
  const errors = new Map<string, string>();
  for (const r of dirty) {
    const read = readField(r.meta, edits[r.key]!);
    if ("error" in read) errors.set(r.key, read.error);
  }
  const needle = filter.trim().toLowerCase();
  const matches = (r: Row) =>
    !needle || `${r.meta.label} ${r.meta.help} ${r.name} ${SECTIONS[r.section]?.title ?? r.section}`.toLowerCase().includes(needle);

  const save = async () => {
    setTried(true);
    if (errors.size) {
      // The first setting that cannot be saved, in view and in hand.
      requestAnimationFrame(() => {
        const row = document.querySelector<HTMLElement>(".g-cfg-row[data-error]");
        row?.scrollIntoView({ block: "center", behavior: "smooth" });
        row?.querySelector<HTMLElement>("input, button")?.focus({ preventScroll: true });
      });
      return;
    }
    if (!config) return;
    const values: Record<string, Record<string, unknown>> = {};
    for (const r of dirty) {
      const read = readField(r.meta, edits[r.key]!);
      if ("value" in read) values[r.section] = { ...(values[r.section] ?? {}), [r.name]: read.value };
    }
    const later = dirty.filter((r) => !r.meta.live).length;
    if ((await act("config.set", { values })) !== null) {
      say(
        later ? `Saved. ${later === dirty.length ? "They take" : `${later} of them take`} effect at the next start` : "Saved, and in effect now",
        "success",
      );
      await load();
    }
  };

  if (!config) return <p className="g-c-tertiary g-s-sm">The configuration could not be read.</p>;
  const file = toToml(config);
  return (
    <div className="g-cfg" data-testid="config">
      <div className="g-cfg-bar">
        <label className="g-cfg-filter">
          <svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" aria-hidden="true">
            <circle cx="11" cy="11" r="6.5" />
            <path d="m20 20-4.2-4.2" />
          </svg>
          <input type="search" placeholder="Filter settings" aria-label="Filter settings" value={filter} onChange={(e) => setFilter(e.target.value)} disabled={asFile} />
        </label>
        <div className="g-cfg-seg" role="radiogroup" aria-label="Show">
          <button type="button" role="radio" aria-checked={!asFile} onClick={() => setAsFile(false)}>
            Settings
          </button>
          <button type="button" role="radio" aria-checked={asFile} onClick={() => setAsFile(true)} data-testid="cfg-as-file">
            As the file
          </button>
        </div>
        <button type="button" className="g-btn g-btn-ghost g-btn-sm" onClick={() => void load()}>
          Reload
        </button>
      </div>
      {!computer && <p className="g-c-tertiary g-s-sm">Settings can be changed on the computer itself; here they can be read.</p>}

      {asFile ? (
        <div className="g-cfg-file">
          <button
            type="button"
            className="g-btn g-btn-secondary g-btn-sm"
            onClick={() =>
              void navigator.clipboard?.writeText(file).then(
                () => say("The settings file copied", "success"),
                () => say("This browser would not copy: select the text instead", "warning"),
              )
            }
          >
            Copy
          </button>
          <pre>{file}</pre>
        </div>
      ) : (
        sections.map(({ section, rows }) => {
          const meta = SECTIONS[section];
          const shownRows = rows.filter(matches);
          if (!shownRows.length) return null;
          return (
            <section key={section} className="g-cfg-sec" aria-labelledby={`${base}-${section}`}>
              <header>
                <h4 id={`${base}-${section}`}>{meta?.title ?? section}</h4>
                {meta?.about && <p>{meta.about}</p>}
              </header>
              <div className="g-cfg-rows">
                {shownRows.map((r) => {
                  const text = edits[r.key] ?? showValue(r.value);
                  const labelId = `${base}-${r.key}`;
                  const isDirty = edits[r.key] !== undefined && edits[r.key] !== showValue(r.value);
                  const error = (tried || r.meta.kind.type !== "number") && errors.get(r.key);
                  const parsed = readField(r.meta, text);
                  const off = "value" in parsed && isChanged(r.meta, parsed.value);
                  return (
                    <div key={r.key} className="g-cfg-row" data-dirty={isDirty || undefined} data-error={error ? "" : undefined}>
                      <div className="g-cfg-what">
                        <span id={labelId} className="g-cfg-label">
                          {r.meta.label}
                          {off && <i className="g-cfg-off" title="Different from a fresh install" aria-label="changed from the default" />}
                        </span>
                        {r.meta.help && <small>{r.meta.help}</small>}
                        <code className="g-cfg-key g-selectable">{`[${r.section}] ${r.name}`}</code>
                      </div>
                      <div className="g-cfg-ctl">
                        <Control row={r} text={text} set={(t) => setEdits((e) => ({ ...e, [r.key]: t }))} disabled={!computer} labelId={labelId} />
                        {error && <span className="g-cfg-err" role="alert">{error}</span>}
                        {(!r.meta.live || (off && computer && r.meta.def !== undefined)) && (
                        <span className="g-cfg-when">
                          {!r.meta.live && <span className="g-cfg-later">At the next start</span>}
                          {off && computer && r.meta.def !== undefined && (
                            <button
                              type="button"
                              className="g-cfg-reset"
                              onClick={() => setEdits((e) => ({ ...e, [r.key]: showValue(r.meta.def) }))}
                            >
                              {`Reset to ${shown(r, showValue(r.meta.def))}`}
                            </button>
                          )}
                        </span>
                        )}
                      </div>
                    </div>
                  );
                })}
              </div>
            </section>
          );
        })
      )}
      {!asFile && needle && !all.some(matches) && <p className="g-c-tertiary g-s-sm">No setting matches “{filter}”.</p>}
      {!asFile && (
        <p className="g-c-tertiary g-s-sm g-cfg-note">Keyboard shortcuts and speakers' names are changed where they are used: Settings, Keyboard shortcuts, and a speaker's details.</p>
      )}

      {dirty.length > 0 && computer && (
        <div className="g-cfg-save" role="region" aria-label="Unsaved changes" data-testid="cfg-pending">
          <div className="g-cfg-changes">
            <b>{`${dirty.length} unsaved ${dirty.length === 1 ? "change" : "changes"}`}</b>
            <span>
              {dirty.map((r) => (
                <span key={r.key} className="g-cfg-chip" data-error={errors.has(r.key) || undefined}>
                  {r.meta.label}: <s>{shown(r, showValue(r.value))}</s> → {shown(r, edits[r.key]!)}
                </span>
              ))}
            </span>
          </div>
          <button type="button" className="g-btn g-btn-ghost g-btn-sm" onClick={() => setEdits({})}>
            Discard
          </button>
          <button type="button" className="g-btn g-btn-primary g-btn-sm" onClick={() => void save()} data-testid="config-save">
            Save
          </button>
        </div>
      )}
    </div>
  );
}
