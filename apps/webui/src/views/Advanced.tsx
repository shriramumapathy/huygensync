// Advanced: the engine's figures, what the takeover holds, and stopping the daemon. (The saved settings
// have their own editor: config/ConfigEditor.tsx.)
import { useCallback, useEffect, useState } from "react";
import { Badge, Button, Card, Heading, Text } from "../ui/kit";

import { useHuysync } from "../api/HuysyncContext";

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
