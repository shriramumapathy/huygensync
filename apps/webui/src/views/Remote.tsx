// The phone remote (P10) and guests (P20, P21), in three parts: pairing a phone (a QR code of the address
// with a one-time code, valid for five minutes), inviting a guest (a key-link for some hours, to listen on
// their own headphones or to play to the speakers), and one list of every phone and guest with the time
// left and Revoke. Pairing and inviting are only offered on the computer itself.
import qrcode from "qrcode-generator";
import { useCallback, useEffect, useMemo, useState, type CSSProperties } from "react";

import { useHuysync } from "../api/HuysyncContext";
import { EmptyState, SkeletonCard } from "../ui/Feedback";
import {
  Badge,
  Button,
  Card,
  Heading,
  Text,
  TextInput,
} from "../ui/kit";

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

const ROLE_WORDS: Record<string, string> = {
  listener: "Listens on their headphones",
  speaker: "Plays to the speakers",
  phone: "Phone remote",
};

function roleOf(scope?: string): "listener" | "speaker" | "phone" {
  return scope?.startsWith("listener:") ? "listener" : scope === "speaker" ? "speaker" : "phone";
}

function timeLeft(until: number, now: number): string {
  const m = Math.max(0, Math.round((until * 1000 - now) / 60000));
  return m >= 60 ? `${Math.floor(m / 60)} h ${String(m % 60).padStart(2, "0")}` : `${m} min`;
}

/** A small ring for time left: full when the link is new, empty when it ends. */
function Countdown({ left, total, label }: { left: number; total: number; label: string }) {
  const c = 2 * Math.PI * 9;
  const v = total > 0 ? Math.max(0, Math.min(1, left / total)) : 0;
  return (
    <span className="g-countdown" role="img" aria-label={label}>
      <svg viewBox="0 0 24 24" width="20" height="20" aria-hidden="true">
        <circle cx="12" cy="12" r="9" className="g-ring-track" />
        <circle cx="12" cy="12" r="9" className="g-ring-fill" strokeDasharray={c} strokeDashoffset={c * (1 - v)} />
      </svg>
    </span>
  );
}

export function RemoteCard() {
  const { call, act, events, computer, say } = useHuysync();
  const [status, setStatus] = useState<RemoteStatus | null>(null);
  const [loaded, setLoaded] = useState(false);
  const [pairing, setPairing] = useState<{ code: string; urls: string[]; until: number } | null>(null);
  const [now, setNow] = useState(() => Date.now());
  const load = useCallback(async () => {
    try {
      setStatus((await call("remote.status", {})) as RemoteStatus);
    } catch {
      setStatus(null);
    } finally {
      setLoaded(true);
    }
  }, [call]);
  useEffect(() => void load(), [load]);
  const last = events[0];
  useEffect(() => {
    if (last?.type === "remote_changed") void load();
  }, [last, load]);
  // A clock for the countdowns; faster while a code is shown, so the phone appears as soon as it pairs.
  useEffect(() => {
    const t = setInterval(
      () => {
        setNow(Date.now());
        if (pairing) void load();
      },
      pairing ? 1500 : 30000,
    );
    return () => clearInterval(t);
  }, [pairing, load]);
  const before = status?.devices?.length ?? 0;
  const [startCount, setStartCount] = useState(0);
  useEffect(() => {
    if (pairing && before > startCount) {
      setPairing(null); // the phone paired
      say("Phone paired", "success");
    }
  }, [pairing, before, startCount, say]);
  const left = pairing ? Math.max(0, Math.round((pairing.until - now) / 1000)) : 0;
  useEffect(() => {
    if (pairing && left === 0) setPairing(null);
  }, [pairing, left]);

  if (!loaded)
    return (
      <Card padding={5}>
        <SkeletonCard rows={2} />
      </Card>
    );
  if (!status) return null;
  const devices = status.devices ?? [];
  const hasAddress = !!status.urls?.length;
  return (
    <Card padding={5} data-testid="remote">
      <div className="hs-panel-title">
        <Heading level={3}>Phone remote and guests</Heading>
        <Badge variant={status.enabled ? "success" : "neutral"} label={status.enabled ? "on this network" : "off"} />
      </div>
      {!status.available ? (
        <Text color="secondary" size="sm">
          Control HuygenSync from a phone on the same network, and let guests listen or play to the speakers. Start the
          daemon with --remote, or set remote = true under [api] in the configuration and restart it.
        </Text>
      ) : (
        <div className="g-remote2">
          <section className="g-remote-pane" aria-label="Pair a phone">
            <h4 className="g-remote-h">Pair a phone</h4>
            {pairing ? (
              <div className="g-pair" data-testid="pairing">
                {pairing.urls[0] && <Qr text={`${pairing.urls[0]}#pair=${pairing.code}`} />}
                <div className="g-pair-text">
                  <span className="g-label">Scan with the phone’s camera, or open the address and type</span>
                  <span className="g-num g-pair-code" data-testid="pairing-code">
                    {`${pairing.code.slice(0, 4)}-${pairing.code.slice(4)}`}
                  </span>
                  <span className="g-pair-left g-c-tertiary g-s-sm">
                    <Countdown left={left} total={300} label={`${left} seconds left`} />
                    {`works once · ${Math.floor(left / 60)}:${String(left % 60).padStart(2, "0")} left`}
                  </span>
                  {pairing.urls.map((u) => (
                    <span key={u} className="g-num g-c-secondary g-pair-url">
                      {u}
                    </span>
                  ))}
                  <Button label="Cancel" size="sm" variant="ghost" onClick={() => setPairing(null)} />
                </div>
              </div>
            ) : (
              <>
                <Text color="secondary" size="sm">
                  {hasAddress
                    ? `Phones on this network reach HuygenSync at ${status.urls!.join(", ")}.`
                    : "This computer has no address on a private network yet."}
                </Text>
                {computer && (
                  <Button
                    label="Pair a phone"
                    variant="primary"
                    isDisabled={!hasAddress}
                    data-testid="pair-phone"
                    clickAction={async () => {
                      const r = (await act("remote.pair", {})) as (RemoteStatus & { expires_in_s?: number }) | null;
                      if (r?.code) {
                        setStartCount(devices.length);
                        setNow(Date.now());
                        setPairing({ code: r.code, urls: r.urls ?? [], until: Date.now() + (r.expires_in_s ?? 300) * 1000 });
                      }
                    }}
                  />
                )}
              </>
            )}
            {computer && status.https && status.setup_urls?.[0] && (
              <details className="g-remote-more" data-testid="phone-setup">
                <summary>First time on a phone: trust this computer</summary>
                <div className="g-pair">
                  <Qr text={status.setup_urls[0]} />
                  <div className="g-pair-text">
                    <Text color="secondary" size="sm">
                      Scan this with the phone and follow the steps there: it installs this computer&apos;s certificate, so the
                      phone can open HuygenSync over HTTPS. Once per phone.
                    </Text>
                    <span className="g-label">The phone must show this fingerprint</span>
                    <span className="g-num g-fingerprint" data-testid="fingerprint">
                      {status.fingerprint}
                    </span>
                    <span className="g-num g-c-secondary g-pair-url">{status.setup_urls[0]}</span>
                  </div>
                </div>
              </details>
            )}
          </section>
          {computer && <Invite hasAddress={hasAddress} onInvited={() => void load()} />}
          <section className="g-remote-pane g-remote-wide" aria-label="Phones and guests" data-testid="remote-devices">
            <h4 className="g-remote-h">
              Phones and guests <span className="g-c-tertiary g-s-sm">{devices.length ? `${devices.length}` : ""}</span>
            </h4>
            {devices.length === 0 ? (
              <EmptyState
                icon="M17 21v-2a4 4 0 0 0-4-4H5a4 4 0 0 0-4 4v2M9 11a4 4 0 1 0 0-8 4 4 0 0 0 0 8zM23 21v-2a4 4 0 0 0-3-3.9M16 3.1a4 4 0 0 1 0 7.8"
                title="No phones or guests yet"
              >
                Pair a phone to control HuygenSync from it, or invite a guest. They show up here the moment they join.
              </EmptyState>
            ) : (
              <div className="g-guests">
                {devices.map((d) => {
                  const role = roleOf(d.scope);
                  const total = d.expires_at ? Math.max(1, d.expires_at - d.paired_at) : 0;
                  const leftS = d.expires_at ? d.expires_at - now / 1000 : 0;
                  return (
                    <div key={d.id} className="g-guest" data-testid={`device-${d.id}`}>
                      <span className={`g-avatar g-avatar-${role}`} aria-hidden="true">
                        {(d.name || "?").slice(0, 1).toUpperCase()}
                      </span>
                      <span className="g-guest-name">
                        <b>{d.name}</b>
                        <small>{role === "listener" ? `${ROLE_WORDS[role]}: ${d.scope!.slice(9)}` : ROLE_WORDS[role]}</small>
                      </span>
                      <span className="g-guest-time g-c-secondary g-s-sm">
                        {d.expires_at ? (
                          <>
                            <Countdown left={leftS} total={total} label={`${timeLeft(d.expires_at, now)} left`} />
                            {`${timeLeft(d.expires_at, now)} left`}
                          </>
                        ) : (
                          `paired ${new Date(d.paired_at * 1000).toLocaleDateString()}`
                        )}
                      </span>
                      {computer && (
                        <Button
                          label="Revoke"
                          singleFlight
                          size="sm"
                          variant="ghost"
                          clickAction={async () =>
                            void (await act("remote.revoke", { id: d.id }, `${d.name} can no longer use HuygenSync`), await load())
                          }
                        />
                      )}
                    </div>
                  );
                })}
              </div>
            )}
          </section>
        </div>
      )}
    </Card>
  );
}

// Inviting a guest (P20, P21): a link that is a key, for a number of hours. A listener changes only the
// output they were given (their own headphones); a guest speaker's phone joins the speakers.
function Invite({ hasAddress, onInvited }: { hasAddress: boolean; onInvited: () => void }) {
  const { act, telemetry, say } = useHuysync();
  const outputs = telemetry?.devices ?? [];
  const [role, setRole] = useState<"listener" | "speaker">("listener");
  const [output, setOutput] = useState("");
  const [name, setName] = useState("");
  const [hours, setHours] = useState(3);
  const [link, setLink] = useState<{ who: string; url: string } | null>(null);
  const target = output || outputs[0]?.id || "";
  const hoursPct = ((hours - 1) / 47) * 100;
  return (
    <section className="g-remote-pane" aria-label="Invite a guest" data-testid="silent-disco">
      <h4 className="g-remote-h">Invite a guest</h4>
      <div className="g-field">
        <span className="g-label">They can</span>
        <div className="g-chips" role="radiogroup" aria-label="They can">
          {(
            [
              ["listener", "Listen on their headphones"],
              ["speaker", "Play to the speakers"],
            ] as const
          ).map(([v, l]) => (
            <button key={v} type="button" role="radio" className="g-chip" aria-checked={role === v} onClick={() => setRole(v)}>
              {l}
            </button>
          ))}
        </div>
      </div>
      {role === "listener" && (
        <div className="g-field">
          <span className="g-label">Their headphones</span>
          <div className="g-chips" role="radiogroup" aria-label="Their headphones">
            {outputs.map((o) => (
              <button key={o.id} type="button" role="radio" className="g-chip" aria-checked={o.id === target} onClick={() => setOutput(o.id)}>
                {o.name || o.id}
              </button>
            ))}
          </div>
        </div>
      )}
      <TextInput label="Name (optional)" value={name} onChange={setName} placeholder="Who is it for?" />
      <div className="g-field">
        <label className="g-label" htmlFor="guest-hours">
          {`The link works for ${hours} h`}
        </label>
        <input
          id="guest-hours"
          type="range"
          className="g-range"
          min={1}
          max={48}
          step={1}
          value={hours}
          style={{ "--g-pct": `${hoursPct}%` } as CSSProperties}
          onChange={(e) => setHours(Number(e.target.value))}
        />
      </div>
      <Button
        label="Create the link"
        variant="primary"
        isDisabled={!hasAddress || (role === "listener" && !target)}
        data-testid={role === "listener" ? "invite-listener" : "invite-speaker"}
        clickAction={async () => {
          const r = (await act("remote.invite", {
            kind: role,
            ...(role === "listener" ? { output: target } : {}),
            ...(name.trim() ? { name: name.trim() } : {}),
            hours,
          })) as { name?: string; links: string[] } | null;
          if (r?.links[0]) {
            const who = name.trim() || (role === "listener" ? (outputs.find((o) => o.id === target)?.name ?? target) : "your guests");
            setLink({ who, url: r.links[0] });
            say(`Link for ${who} ready`, "success");
          }
          onInvited();
        }}
      />
      {link && (
        <div className="g-pair" data-testid="guest-link">
          <Qr text={link.url} />
          <div className="g-pair-text">
            <span className="g-label">{`For ${link.who}. The link is a key: show it only to them.`}</span>
            <div className="g-linkbox">
              <span className="g-num">{link.url}</span>
              <Button
                label="Copy"
                size="sm"
                clickAction={async () => {
                  try {
                    await navigator.clipboard.writeText(link.url);
                    say("Link copied", "success");
                  } catch {
                    say("This browser did not allow copying; select the link instead", "warning");
                  }
                }}
              />
            </div>
          </div>
        </div>
      )}
    </section>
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
