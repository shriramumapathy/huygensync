// Receivers (P25): AirPlay and Spotify Connect, installed by the owner and playing into the HuygenSync sink.
// The daemon only looks at them; this card says which are there, whether they play into HuygenSync, and
// what they play. It asks again every few seconds while it is shown.
import { useCallback, useEffect, useState } from "react";

import { useHuysync } from "../api/HuysyncContext";
import { Badge, Card, Heading, Text } from "../ui/kit";

interface Receiver {
  id: string;
  name: string;
  program: string;
  installed: boolean;
  running: boolean;
  playing: boolean;
  routed?: boolean;
  artist?: string;
  title?: string;
}

export function ReceiversCard() {
  const { call } = useHuysync();
  const [list, setList] = useState<Receiver[] | null>(null);
  const [note, setNote] = useState("");
  const load = useCallback(async () => {
    try {
      const r = (await call("receivers.list", {})) as {
        receivers: Receiver[];
        looked: boolean;
        note: string;
      };
      setList(r.looked ? r.receivers : []);
      setNote(r.note);
    } catch {
      setList([]);
    }
  }, [call]);
  useEffect(() => {
    void load();
    const t = window.setInterval(() => void load(), 5000);
    return () => window.clearInterval(t);
  }, [load]);
  return (
    <Card padding={5} data-testid="receivers">
      <Heading level={3}>Receivers</Heading>
      <Text color="secondary" size="sm">
        AirPlay and Spotify Connect play into HuygenSync when installed and set
        up as the examples in packaging/receivers/ show. HuygenSync never starts
        them.
      </Text>
      <div
        style={{
          display: "flex",
          flexDirection: "column",
          gap: 8,
          marginTop: 12,
        }}
      >
        {list?.length === 0 && (
          <Text color="secondary">
            This daemon does not look for receivers.
          </Text>
        )}
        {list?.map((r) => (
          <div
            key={r.id}
            className="hs-row"
            style={{ justifyContent: "space-between" }}
            data-testid={`receiver-${r.id}`}
          >
            <Text weight="semibold">{r.name}</Text>
            <div className="hs-row">
              {!r.installed ? (
                <Badge variant="neutral" label="not installed" />
              ) : (
                <>
                  {r.routed === false && (
                    <Badge
                      variant="warning"
                      label="not playing into HuygenSync"
                    />
                  )}
                  <Badge
                    variant={r.running ? "success" : "neutral"}
                    label={r.running ? r.program : `${r.program} stopped`}
                  />
                  {r.playing && (
                    <Text size="sm">
                      {[r.artist, r.title].filter(Boolean).join(" – ") ||
                        "playing"}
                    </Text>
                  )}
                </>
              )}
            </div>
          </div>
        ))}
      </div>
      {note && (
        <Text color="secondary" size="sm">
          {note}
        </Text>
      )}
    </Card>
  );
}
