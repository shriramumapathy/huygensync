// Advanced: the saved configuration as it is in the file, the engine's figures, what the takeover holds,
// and stopping the daemon.
import { useCallback, useEffect, useState } from "react";
import { Badge, Button, Card, Heading, Text, TextInput } from "../ui/kit";

import { useHuysync } from "../api/HuysyncContext";

type Section = Record<string, unknown>;
type Config = Record<string, Section>;

// A typed value back from what was typed: numbers and true/false as such, the rest as text.
export function parseValue(text: string, was: unknown): unknown {
  // Unset (null): stays unset when left empty; a number when it reads as one.
  if (was === null || was === undefined) {
    const t = text.trim();
    if (t === "" || t === "null") return null;
    const n = Number(t);
    return Number.isFinite(n) ? n : t;
  }
  if (typeof was === "number") {
    const n = Number(text);
    return Number.isFinite(n) && text.trim() !== "" ? n : was;
  }
  if (typeof was === "boolean") return text.trim() === "true";
  return text;
}

export function ConfigCard() {
  const { call, act, computer } = useHuysync();
  const [config, setConfig] = useState<Config | null>(null);
  const [edits, setEdits] = useState<Record<string, string>>({});
  const load = useCallback(async () => {
    try {
      setConfig((await call("config.get", {})) as Config);
      setEdits({});
    } catch {
      setConfig(null);
    }
  }, [call]);
  useEffect(() => void load(), [load]);
  const changed = Object.keys(edits);
  return (
    <Card padding={5} className="hs-wide" data-testid="config">
      <div className="hs-panel-title">
        <Heading level={3}>Configuration</Heading>
        <div className="hs-row">
          <Button label="Reload" size="sm" variant="ghost" clickAction={load} />
          {computer && (
            <Button
              label={
                changed.length
                  ? `Save ${changed.length} change${changed.length > 1 ? "s" : ""}`
                  : "Save"
              }
              size="sm"
              variant="primary"
              isDisabled={!config || changed.length === 0}
              data-testid="config-save"
              clickAction={async () => {
                if (!config) return;
                const values: Config = {};
                for (const key of changed) {
                  const [section, name] = key.split(".") as [string, string];
                  values[section] = {
                    ...(values[section] ?? {}),
                    [name]: parseValue(
                      edits[key] ?? "",
                      config[section]?.[name],
                    ),
                  };
                }
                if (
                  (await act(
                    "config.set",
                    { values },
                    "configuration saved",
                  )) !== null
                )
                  await load();
              }}
            />
          )}
        </div>
      </div>
      <Text color="secondary" size="sm">
        What the configuration file holds. What the running engine can take is
        applied at once; the rest at the next start.
      </Text>
      {config &&
        Object.entries(config).map(([section, values]) =>
          values && typeof values === "object" ? (
            <div key={section} style={{ marginTop: 10 }}>
              <Text weight="semibold">{`[${section}]`}</Text>
              <div className="hs-config-grid">
                {Object.entries(values)
                  .filter(([, v]) => typeof v !== "object" || v === null)
                  .map(([name, v]) => {
                    const key = `${section}.${name}`;
                    return (
                      <TextInput
                        key={key}
                        label={name}
                        size="sm"
                        value={edits[key] ?? (v === null ? "" : String(v))}
                        placeholder={v === null ? "not set" : undefined}
                        onChange={(t) => setEdits((e) => ({ ...e, [key]: t }))}
                      />
                    );
                  })}
              </div>
            </div>
          ) : null,
        )}
    </Card>
  );
}

export function EngineCard() {
  const { call, act, events, computer } = useHuysync();
  const [status, setStatus] = useState<Record<string, unknown> | null>(null);
  const [members, setMembers] = useState<number | null>(null);
  const [own, setOwn] = useState<Record<string, unknown> | null>(null);
  const [confirm, setConfirm] = useState(false);
  const load = useCallback(async () => {
    try {
      setStatus((await call("engine.status", {})) as Record<string, unknown>);
      setMembers(
        ((await call("group.list", {})) as { members: unknown[] }).members
          .length,
      );
      setOwn((await call("ownership.get", {})) as Record<string, unknown>);
    } catch {
      setStatus(null);
    }
  }, [call]);
  useEffect(() => void load(), [load]);
  const last = events[0];
  useEffect(() => {
    if (last?.type === "ownership_changed" || last?.type === "group_changed")
      void load();
  }, [last, load]);
  const shown = status
    ? Object.entries(status).filter(([, v]) => typeof v !== "object")
    : [];
  const held = Array.isArray(own?.held) ? (own.held as unknown[]) : [];
  return (
    <Card padding={5} data-testid="engine">
      <div className="hs-panel-title">
        <Heading level={3}>Engine status</Heading>
        <Button label="Refresh" size="sm" variant="ghost" clickAction={load} />
      </div>
      {members !== null && (
        <Text
          color="secondary"
          size="sm"
        >{`${members} output${members === 1 ? "" : "s"} in the group`}</Text>
      )}
      {shown.map(([k, v]) => (
        <div
          key={k}
          className="hs-row"
          style={{ justifyContent: "space-between" }}
        >
          <Text color="secondary" size="sm">
            {k.replaceAll("_", " ")}
          </Text>
          <Text size="sm">
            {typeof v === "number"
              ? Number.isInteger(v)
                ? String(v)
                : v.toFixed(2)
              : String(v)}
          </Text>
        </div>
      ))}
      {own && (
        <div style={{ marginTop: 10 }}>
          <Text weight="semibold">Taken from the desktop</Text>
          {held.length === 0 && (
            <Text color="secondary" size="sm">
              nothing
            </Text>
          )}
          <ul className="hs-list">
            {held.map((a, i) => (
              <li key={i}>
                <Text color="secondary" size="sm">
                  {typeof a === "string" ? a : JSON.stringify(a)}
                </Text>
              </li>
            ))}
          </ul>
        </div>
      )}
      <div
        className="hs-row"
        style={{ marginTop: 14, display: computer ? undefined : "none" }}
      >
        {!confirm ? (
          <Button
            label="Stop the daemon…"
            variant="ghost"
            onClick={() => setConfirm(true)}
          />
        ) : (
          <>
            <Badge
              variant="warning"
              label="Outputs go back to the desktop; this page loses its connection."
            />
            <Button
              label="Stop it"
              variant="primary"
              data-testid="shutdown"
              clickAction={async () =>
                void (await act("engine.shutdown", {}, "stopping"))
              }
            />
            <Button
              label="Keep running"
              variant="ghost"
              onClick={() => setConfirm(false)}
            />
          </>
        )}
      </div>
    </Card>
  );
}
