// The phone remote (P10) and guests (P20, P21), in three parts: pairing a phone (a QR code of the address
// with a one-time code, valid for five minutes), inviting a guest (views/guests InviteFlow, the same as on
// Speakers), and one list of every phone and guest with the time left and Revoke. Pairing and inviting
// are only offered on the computer itself.
import { useEffect, useState } from "react";

import { useHuysync } from "../api/HuysyncContext";
import { EmptyState, SkeletonCard } from "../ui/Feedback";
import { Qr } from "../ui/Qr";
import { Badge, Button, Card, Heading, Text } from "../ui/kit";
import { Countdown, hueOf, InviteFlow, timeLeft, useRemote } from "./guests/Guests";

const ROLE_WORDS: Record<string, string> = {
  listener: "Listens on their headphones",
  speaker: "Plays to the speakers",
  phone: "Phone remote",
};

function roleOf(scope?: string): "listener" | "speaker" | "phone" {
  return scope?.startsWith("listener:") ? "listener" : scope === "speaker" ? "speaker" : "phone";
}

export function RemoteCard() {
  const { act, computer, say } = useHuysync();
  const { status, loaded, load } = useRemote();
  const [pairing, setPairing] = useState<{ code: string; urls: string[]; until: number } | null>(null);
  const [now, setNow] = useState(() => Date.now());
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
                  {hasAddress ? (
                    <>
                      Phones on this network reach HuygenSync at{" "}
                      <span className="g-selectable">{status.urls!.join(", ")}</span>.
                    </>
                  ) : (
                    "This computer has no address on a private network yet."
                  )}
                </Text>
                {computer && (
                  <Button
                    label="Pair a phone"
                    variant="primary"
                    isDisabled={!hasAddress}
                    data-testid="pair-phone"
                    clickAction={async () => {
                      const r = (await act("remote.pair", {})) as { code?: string; urls?: string[]; expires_in_s?: number } | null;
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
          {computer && (
            <section className="g-remote-pane" aria-label="Invite a guest" data-testid="silent-disco">
              <h4 className="g-remote-h">Invite a guest</h4>
              <InviteFlow disabled={!hasAddress} onInvited={() => void load()} />
            </section>
          )}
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
                      <span
                        className={`g-avatar g-avatar-${role}`}
                        aria-hidden="true"
                        style={{ "--g-hue": hueOf(d.name || "?") } as React.CSSProperties}
                      >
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
