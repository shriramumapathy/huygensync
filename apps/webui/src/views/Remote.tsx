// The phone remote (P10): whether this computer listens on the network, the paired phones (revoke), and
// pairing a new one: a QR code of the address with a one-time code, valid for five minutes. Pairing is
// only offered on the computer itself; on a phone this card says where it is connected.
import qrcode from "qrcode-generator";
import { useCallback, useEffect, useMemo, useState } from "react";

import { useHuysync } from "../api/HuysyncContext";
import { Badge, Button, Card, Heading, Text } from "../ui/kit";

interface RemoteStatus {
  available: boolean;
  enabled?: boolean;
  port?: number;
  urls?: string[];
  https?: boolean; // P19: phones use HTTPS, after trusting this computer's authority once
  setup_urls?: string[];
  fingerprint?: string;
  devices?: {
    id: string;
    name: string;
    paired_at: number;
    scope?: string;
    expires_at?: number;
  }[];
  pairing_left_s?: number;
  code?: string;
}

// The QR code as SVG squares: no markup from strings.
function Qr({ text }: { text: string }) {
  const cells = useMemo(() => {
    const q = qrcode(0, "M");
    q.addData(text);
    q.make();
    const n = q.getModuleCount();
    const dark: { x: number; y: number }[] = [];
    for (let y = 0; y < n; y++)
      for (let x = 0; x < n; x++) if (q.isDark(y, x)) dark.push({ x, y });
    return { n, dark };
  }, [text]);
  const size = cells.n + 8;
  return (
    <svg
      viewBox={`-4 -4 ${size} ${size}`}
      width={200}
      height={200}
      role="img"
      aria-label="QR code of the pairing address"
      style={{ borderRadius: 12, background: "#ffffff" }}
    >
      {cells.dark.map((c) => (
        <rect
          key={`${c.x}-${c.y}`}
          x={c.x}
          y={c.y}
          width={1.02}
          height={1.02}
          fill="#0b0d12"
        />
      ))}
    </svg>
  );
}

export function RemoteCard() {
  const { call, act, events, computer } = useHuysync();
  const [status, setStatus] = useState<RemoteStatus | null>(null);
  const [pairing, setPairing] = useState<{
    code: string;
    urls: string[];
    until: number;
  } | null>(null);
  const [now, setNow] = useState(() => Date.now());
  const onComputer = computer;
  const load = useCallback(async () => {
    try {
      setStatus((await call("remote.status", {})) as RemoteStatus);
    } catch {
      setStatus(null);
    }
  }, [call]);
  useEffect(() => void load(), [load]);
  const last = events[0];
  useEffect(() => {
    if (last?.type === "remote_changed") void load();
  }, [last, load]);
  // While a code is shown: count down, and watch for the phone to appear in the list.
  useEffect(() => {
    if (!pairing) return;
    const t = setInterval(() => {
      setNow(Date.now());
      void load();
    }, 1500);
    return () => clearInterval(t);
  }, [pairing, load]);
  const before = status?.devices?.length ?? 0;
  const [startCount, setStartCount] = useState(0);
  useEffect(() => {
    if (pairing && before > startCount) setPairing(null); // the phone paired
  }, [pairing, before, startCount]);
  const left = pairing
    ? Math.max(0, Math.round((pairing.until - now) / 1000))
    : 0;
  useEffect(() => {
    if (pairing && left === 0) setPairing(null);
  }, [pairing, left]);

  if (!status) return null;
  return (
    <Card padding={5} data-testid="remote">
      <div className="hs-panel-title">
        <Heading level={3}>Phone remote</Heading>
        <Badge
          variant={status.enabled ? "success" : "neutral"}
          label={status.enabled ? "listening" : "off"}
        />
      </div>
      {!status.available ? (
        <Text color="secondary" size="sm">
          Control HuygenSync from a phone on the same network. Start the daemon
          with --remote, or set remote = true under [api] in the configuration
          (below) and restart it.
        </Text>
      ) : (
        <>
          <Text color="secondary" size="sm">
            {status.urls?.length
              ? `Phones on this network reach it at ${status.urls.join(", ")}`
              : "This computer has no address on a private network yet."}
          </Text>
          {(status.devices ?? []).map((d) => (
            <div
              key={d.id}
              className="g-row-between"
              style={{ alignItems: "center" }}
            >
              <span style={{ display: "flex", flexDirection: "column" }}>
                <span style={{ fontWeight: 600 }}>{d.name}</span>
                <span className="g-label">
                  {`${d.scope?.startsWith("listener:") ? `listener of ${d.scope.slice(9)}` : d.scope === "speaker" ? "guest speaker" : "phone"} · ${
                    d.expires_at
                      ? `until ${new Date(d.expires_at * 1000).toLocaleTimeString([], { hour: "2-digit", minute: "2-digit" })}`
                      : `paired ${new Date(d.paired_at * 1000).toLocaleDateString()}`
                  } · ${d.id}`}
                </span>
              </span>
              {onComputer && (
                <Button
                  label="Revoke"
                  size="sm"
                  variant="ghost"
                  clickAction={async () =>
                    void (
                      await act(
                        "remote.revoke",
                        { id: d.id },
                        `${d.name} revoked`,
                      ),
                      await load()
                    )
                  }
                />
              )}
            </div>
          ))}
          {!status.devices?.length && (
            <Text color="secondary" size="sm">
              No phone paired yet.
            </Text>
          )}
          {onComputer && (
            <SilentDisco
              hasAddress={!!status.urls?.length}
              onInvited={() => void load()}
            />
          )}
          {onComputer && (
            <GuestSpeakerLink
              hasAddress={!!status.urls?.length}
              onInvited={() => void load()}
            />
          )}
          {onComputer && status.https && status.setup_urls?.[0] && (
            <details data-testid="phone-setup">
              <summary className="g-label" style={{ cursor: "pointer" }}>
                First time on a phone: trust this computer
              </summary>
              <div
                className="hs-row"
                style={{ alignItems: "flex-start", gap: 20, marginTop: 10 }}
              >
                <Qr text={status.setup_urls[0]} />
                <div
                  style={{
                    display: "flex",
                    flexDirection: "column",
                    gap: 8,
                    minWidth: 0,
                  }}
                >
                  <Text color="secondary" size="sm">
                    Scan this with the phone and follow the steps there: it
                    installs this computer&apos;s certificate, so the phone can
                    open HuygenSync over HTTPS. Once per phone.
                  </Text>
                  <span className="g-label">
                    The phone must show this fingerprint:
                  </span>
                  <span
                    className="g-num"
                    style={{ fontSize: 12, wordBreak: "break-all" }}
                    data-testid="fingerprint"
                  >
                    {status.fingerprint}
                  </span>
                  <span
                    className="g-num g-c-secondary"
                    style={{ fontSize: 12.5 }}
                  >
                    {status.setup_urls[0]}
                  </span>
                </div>
              </div>
            </details>
          )}
          {onComputer && !pairing && (
            <Button
              label="Pair a phone"
              variant="primary"
              isDisabled={!status.urls?.length}
              data-testid="pair-phone"
              clickAction={async () => {
                const r = (await act("remote.pair", {})) as
                  (RemoteStatus & { expires_in_s?: number }) | null;
                if (r?.code) {
                  setStartCount(status.devices?.length ?? 0);
                  setNow(Date.now());
                  setPairing({
                    code: r.code,
                    urls: r.urls ?? [],
                    until: Date.now() + (r.expires_in_s ?? 300) * 1000,
                  });
                }
              }}
            />
          )}
          {pairing && (
            <div
              className="hs-row"
              style={{ alignItems: "flex-start", gap: 20 }}
              data-testid="pairing"
            >
              {pairing.urls[0] && (
                <Qr text={`${pairing.urls[0]}#pair=${pairing.code}`} />
              )}
              <div
                style={{
                  display: "flex",
                  flexDirection: "column",
                  gap: 8,
                  minWidth: 0,
                }}
              >
                <span className="g-label">
                  Scan with the phone&apos;s camera, or open the address and
                  enter the code
                </span>
                <span
                  className="g-num"
                  style={{
                    fontSize: 28,
                    fontWeight: 600,
                    letterSpacing: "0.12em",
                  }}
                  data-testid="pairing-code"
                >
                  {`${pairing.code.slice(0, 4)}-${pairing.code.slice(4)}`}
                </span>
                {pairing.urls.map((u) => (
                  <span
                    key={u}
                    className="g-num g-c-secondary"
                    style={{ fontSize: 12.5, wordBreak: "break-all" }}
                  >
                    {u}
                  </span>
                ))}
                <span className="g-label">{`works once · ${Math.floor(left / 60)}:${String(left % 60).padStart(2, "0")} left`}</span>
                <Button
                  label="Cancel"
                  size="sm"
                  variant="ghost"
                  onClick={() => setPairing(null)}
                />
              </div>
            </div>
          )}
        </>
      )}
    </Card>
  );
}

// Silent disco (P20): a guest link for one person's own headphones. They change only that output; the
// link is a key, it ends after the hours chosen, and it is revoked like a phone.
function SilentDisco({
  hasAddress,
  onInvited,
}: {
  hasAddress: boolean;
  onInvited: () => void;
}) {
  const { act, telemetry } = useHuysync();
  const outputs = telemetry?.devices ?? [];
  const [output, setOutput] = useState("");
  const [link, setLink] = useState<{ name: string; url: string } | null>(null);
  const target = output || outputs[0]?.id || "";
  return (
    <details data-testid="silent-disco">
      <summary className="g-label" style={{ cursor: "pointer" }}>
        Silent disco: give someone their own headphones
      </summary>
      <div
        style={{
          display: "flex",
          flexDirection: "column",
          gap: 8,
          marginTop: 10,
        }}
      >
        <Text color="secondary" size="sm">
          They scan the code with their phone and can change only these
          headphones (volume, sound). The link works for 12 hours, or until you
          revoke it.
        </Text>
        <div className="hs-row" style={{ flexWrap: "wrap" }}>
          {outputs.map((o) => (
            <Button
              key={o.id}
              label={o.name || o.id}
              size="sm"
              variant={o.id === target ? "primary" : "secondary"}
              clickAction={async () => setOutput(o.id)}
            />
          ))}
        </div>
        <Button
          label="Make the link"
          size="sm"
          variant="primary"
          isDisabled={!target || !hasAddress}
          data-testid="invite-listener"
          clickAction={async () => {
            const r = (await act("remote.invite", {
              kind: "listener",
              output: target,
              hours: 12,
            })) as { name: string; links: string[] } | null;
            if (r?.links[0])
              setLink({
                name: outputs.find((o) => o.id === target)?.name ?? target,
                url: r.links[0],
              });
            onInvited();
          }}
        />
        {link && (
          <div
            className="hs-row"
            style={{ alignItems: "flex-start", gap: 20 }}
            data-testid="guest-link"
          >
            <Qr text={link.url} />
            <span className="g-label">{`For ${link.name}. It is a key: show it only to them.`}</span>
          </div>
        )}
      </div>
    </details>
  );
}

// Guests' phones as speakers (P21): a link that turns a phone into one of the group's speakers. Once it
// joins, it is listed in Speakers like any output and is added to a zone from there.
export function GuestSpeakerLink({
  hasAddress,
  onInvited,
}: {
  hasAddress: boolean;
  onInvited: () => void;
}) {
  const { act } = useHuysync();
  const [link, setLink] = useState<string | null>(null);
  return (
    <details data-testid="guest-speakers">
      <summary className="g-label" style={{ cursor: "pointer" }}>
        Guests&apos; phones as speakers
      </summary>
      <div
        style={{
          display: "flex",
          flexDirection: "column",
          gap: 8,
          marginTop: 10,
        }}
      >
        <Text color="secondary" size="sm">
          A guest scans the code and taps Join; their phone then appears in
          Speakers, where you add it to a zone. Up to eight phones; the link
          works for 12 hours.
        </Text>
        <Button
          label="Make the link"
          size="sm"
          variant="primary"
          isDisabled={!hasAddress}
          data-testid="invite-speaker"
          clickAction={async () => {
            const r = (await act("remote.invite", {
              kind: "speaker",
              hours: 12,
            })) as { links: string[] } | null;
            if (r?.links[0]) setLink(r.links[0]);
            onInvited();
          }}
        />
        {link && (
          <div className="hs-row" style={{ alignItems: "flex-start", gap: 20 }}>
            <Qr text={link} />
            <span className="g-label">
              It is a key: show it only to your guests.
            </span>
          </div>
        )}
      </div>
    </details>
  );
}
