// Guests (P20, P21), rebuilt from the owner's review (Issues/ISSUE_10): one model of the phone remote and
// its guests, shown in three ways.
//   RemoteOff     when guests cannot reach this computer yet: a picture of phones around a speaker, one
//                 sentence, and the way to Settings' phone remote.
//   InviteFlow    making a guest link: what the guest may do (two tiles), whose headphones for a listener,
//                 how long the link lasts (chips), an optional name; then the link as a large QR code with
//                 Copy, Share and a ring that runs down to when it ends.
//   GuestPhones   Speakers' card: eight seats that fill as guests' phones join (each with its initial, its
//                 colour and whether it is playing), the links still open, and the invite.
// Settings' RemoteCard (views/Remote.tsx) uses InviteFlow too, so there is one way to invite.
import { useCallback, useEffect, useState, type CSSProperties } from "react";

import { useHuysync } from "../../api/HuysyncContext";
import { Qr } from "../../ui/Qr";
import { TextInput } from "../../ui/kit";
import { useNav } from "../nav";

export interface RemoteDevice {
  id: string;
  name: string;
  paired_at: number;
  scope?: string;
  expires_at?: number;
}

export interface RemoteStatus {
  available: boolean;
  enabled?: boolean;
  port?: number;
  urls?: string[];
  https?: boolean;
  setup_urls?: string[];
  fingerprint?: string;
  devices?: RemoteDevice[];
  pairing_left_s?: number;
  code?: string;
}

export const MAX_GUEST_PHONES = 8;

/** The phone remote's state, read again whenever the daemon says it changed. */
export function useRemote() {
  const { call, events } = useHuysync();
  const [status, setStatus] = useState<RemoteStatus | null>(null);
  const [loaded, setLoaded] = useState(false);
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
  return { status, loaded, load };
}

/** Ticks once in a while, for countdowns. */
export function useNow(ms = 15000): number {
  const [now, setNow] = useState(() => Date.now());
  useEffect(() => {
    const t = setInterval(() => setNow(Date.now()), ms);
    return () => clearInterval(t);
  }, [ms]);
  return now;
}

export function timeLeft(untilS: number, now: number): string {
  const m = Math.max(0, Math.round((untilS * 1000 - now) / 60000));
  return m >= 60 ? `${Math.floor(m / 60)} h ${String(m % 60).padStart(2, "0")}` : `${m} min`;
}

/** A ring for time left: full when the link is new, empty when it ends. */
export function Countdown({ left, total, label, size = 20 }: { left: number; total: number; label: string; size?: number }) {
  const c = 2 * Math.PI * 9;
  const v = total > 0 ? Math.max(0, Math.min(1, left / total)) : 0;
  return (
    <span className="g-countdown" role="img" aria-label={label}>
      <svg viewBox="0 0 24 24" width={size} height={size} aria-hidden="true">
        <circle cx="12" cy="12" r="9" className="g-ring-track" />
        <circle cx="12" cy="12" r="9" className="g-ring-fill" strokeDasharray={c} strokeDashoffset={c * (1 - v)} />
      </svg>
    </span>
  );
}

/** A colour of its own for each guest, from their name. */
export function hueOf(name: string): number {
  let h = 0;
  for (const ch of name) h = (h * 31 + ch.charCodeAt(0)) % 360;
  return h;
}

/** Phones around a speaker, slowly circling: guests are not set up yet. */
export function Gathering() {
  const phones = [0, 72, 144, 216, 288];
  return (
    // Drawn about (60, 60): CSS turns the ring about a point measured from the view box's corner.
    <svg className="g-gst-art" viewBox="0 0 120 120" aria-hidden="true">
      <circle className="g-gst-orbit" cx="60" cy="60" r="40" />
      <circle className="g-gst-orbit g-gst-orbit2" cx="60" cy="60" r="24" />
      <g className="g-gst-spin">
        {phones.map((a) => (
          <g key={a} transform={`translate(60 60) rotate(${a}) translate(0 -40) rotate(${-a})`}>
            <g className="g-gst-phone" style={{ animationDelay: `${a / 120}s` }}>
              <rect x="-6" y="-10" width="12" height="20" rx="3" />
              <line x1="-2" y1="7" x2="2" y2="7" />
            </g>
          </g>
        ))}
      </g>
      <g className="g-gst-hub" transform="translate(60 60)">
        <rect x="-11" y="-15" width="22" height="30" rx="6" />
        <circle cy="4" r="5.5" />
        <circle cy="-8" r="1.6" />
      </g>
    </svg>
  );
}

/** Guests cannot reach this computer yet: say why in a sentence and lead to where it is set up. */
export function RemoteOff({ status }: { status: RemoteStatus | null }) {
  const go = useNav();
  const why = !status?.available
    ? "Guests' phones reach this computer through the phone remote, which is off."
    : "This computer has no address on a home network yet, so guests' phones cannot reach it.";
  return (
    <div className="g-gst-off" data-testid="guests-off">
      <Gathering />
      <div className="g-gst-off-text">
        <b>Let guests join from their phones</b>
        <span>{why} Once it is on, a guest scans a code and their phone plays along with the speakers.</span>
        <button
          type="button"
          className="g-btn g-btn-primary g-btn-md"
          data-testid="guests-setup"
          onClick={() => {
            history.replaceState(null, "", "#set-remote");
            go("settings");
          }}
        >
          Set up the phone remote
        </button>
      </div>
    </div>
  );
}

const HOURS = [1, 3, 12, 48];

function Tile({ on, title, about, icon, onPick, testId }: { on: boolean; title: string; about: string; icon: string; onPick: () => void; testId: string }) {
  return (
    <button type="button" role="radio" aria-checked={on} className="g-gst-tile" data-testid={testId} onClick={onPick}>
      <svg width="22" height="22" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.7" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
        <path d={icon} />
      </svg>
      <span className="g-gst-tile-t">{title}</span>
      <span className="g-gst-tile-a">{about}</span>
    </button>
  );
}

/** A link made: a large QR code, the link with Copy and Share, and a ring running down to when it ends. */
function LinkMade({ link, who, until, onAgain }: { link: string; who: string; until: number; onAgain: () => void }) {
  const { say } = useHuysync();
  const now = useNow(10000);
  const leftS = until - now / 1000;
  const total = Math.max(1, until - (now / 1000 - 1));
  const share = (navigator as Navigator & { share?: (d: { title: string; url: string }) => Promise<void> }).share;
  return (
    <div className="g-gst-made" data-testid="guest-link">
      <div className="g-gst-qr">
        <Qr text={link} size={208} label={`QR code of the guest link for ${who}`} />
      </div>
      <div className="g-gst-made-text">
        <span className="g-gst-made-who">For {who}</span>
        <span className="g-c-secondary g-s-sm">Scan it with the phone&apos;s camera. The link is a key: show it only to them.</span>
        <span className="g-gst-link g-num">{link}</span>
        <div className="g-gst-row">
          <button
            type="button"
            className="g-btn g-btn-secondary g-btn-sm"
            onClick={() =>
              void navigator.clipboard?.writeText(link).then(
                () => say("Link copied", "success", undefined, "guest-copy"),
                () => say("This browser would not copy: select the link instead", "warning", undefined, "guest-copy"),
              )
            }
          >
            Copy
          </button>
          {share && (
            <button
              type="button"
              className="g-btn g-btn-secondary g-btn-sm"
              onClick={() => void share.call(navigator, { title: "Join HuygenSync", url: link }).catch(() => {})}
            >
              Share
            </button>
          )}
          <button type="button" className="g-btn g-btn-ghost g-btn-sm" onClick={onAgain}>
            Make another
          </button>
        </div>
        <span className="g-gst-row g-c-tertiary g-s-sm">
          <Countdown left={leftS} total={total} label={`${timeLeft(until, now)} left`} />
          {`works for ${timeLeft(until, now)}`}
        </span>
      </div>
    </div>
  );
}

/** Making a guest link. `kinds` are what this place offers (Speakers: phones as speakers only). */
export function InviteFlow({
  kinds = ["speaker", "listener"],
  disabled = false,
  onInvited,
}: {
  kinds?: ("listener" | "speaker")[];
  disabled?: boolean;
  onInvited?: () => void;
}) {
  const { act, telemetry, say } = useHuysync();
  const outputs = (telemetry?.devices ?? []).filter((o) => !o.id.startsWith("guest:"));
  const [kind, setKind] = useState<"listener" | "speaker">(kinds[0] ?? "speaker");
  const [output, setOutput] = useState("");
  const [name, setName] = useState("");
  const [hours, setHours] = useState(3);
  const [made, setMade] = useState<{ link: string; who: string; until: number } | null>(null);
  const target = output || outputs[0]?.id || "";
  if (made) return <LinkMade {...made} onAgain={() => setMade(null)} />;
  return (
    <div className="g-gst-invite" data-testid="invite">
      {kinds.length > 1 && (
        <div className="g-gst-tiles" role="radiogroup" aria-label="The guest can">
          <Tile
            on={kind === "speaker"}
            title="Play along on their phone"
            about="Their phone becomes one of the speakers, in time with the rest."
            icon="M8 2h8a2 2 0 0 1 2 2v16a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2zM12 18h.01M9.5 9.5a3.5 3.5 0 0 1 5 0M8 7a6 6 0 0 1 8 0"
            onPick={() => setKind("speaker")}
            testId="invite-kind-speaker"
          />
          <Tile
            on={kind === "listener"}
            title="Their own headphones"
            about="They set the volume of one output, theirs, and nothing else."
            icon="M3 14v-2a9 9 0 0 1 18 0v2M3 14h3v6H4a1 1 0 0 1-1-1zM21 14h-3v6h2a1 1 0 0 0 1-1z"
            onPick={() => setKind("listener")}
            testId="invite-kind-listener"
          />
        </div>
      )}
      {kind === "listener" && (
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
      <div className="g-gst-row g-gst-fields">
        <TextInput label="Name (optional)" value={name} onChange={setName} placeholder={kind === "speaker" ? "Party guests" : "Who is it for?"} />
        <div className="g-field">
          <span className="g-label">The link works for</span>
          <div className="g-chips" role="radiogroup" aria-label="The link works for">
            {HOURS.map((h) => (
              <button key={h} type="button" role="radio" className="g-chip" aria-checked={hours === h} onClick={() => setHours(h)}>
                {h} h
              </button>
            ))}
          </div>
        </div>
      </div>
      <button
        type="button"
        className="g-btn g-btn-primary g-btn-md g-gst-make"
        disabled={disabled || (kind === "listener" && !target)}
        data-testid={kind === "listener" ? "invite-listener" : "invite-speaker"}
        onClick={() =>
          void (async () => {
            const r = (await act("remote.invite", {
              kind,
              ...(kind === "listener" ? { output: target } : {}),
              ...(name.trim() ? { name: name.trim() } : {}),
              hours,
            })) as { links: string[]; expires_at?: number } | null;
            if (r?.links[0]) {
              const who = name.trim() || (kind === "listener" ? (outputs.find((o) => o.id === target)?.name ?? target) : "your guests");
              setMade({ link: r.links[0], who, until: r.expires_at ?? Date.now() / 1000 + hours * 3600 });
              say(`Link for ${who} ready`, "success");
            }
            onInvited?.();
          })()
        }
      >
        Make the link
      </button>
    </div>
  );
}

export interface GuestPhone {
  id: string; // the output: guest:<id>
  name: string;
  inZone: boolean;
}

/** Speakers' card for guests' phones. */
export function GuestPhones({ phones, selected, onPick }: { phones: GuestPhone[]; selected: string; onPick: (id: string) => void }) {
  const { act, state } = useHuysync();
  const { status, loaded, load } = useRemote();
  const now = useNow();
  const [inviting, setInviting] = useState(false);
  const [revoking, setRevoking] = useState("");
  const reachable = !!status?.available && !!status.urls?.length;
  const links = (status?.devices ?? []).filter((d) => d.scope === "speaker");
  const playing = !!state?.source && state.source.kind !== "silence";
  const seats = Array.from({ length: MAX_GUEST_PHONES }, (_, i) => phones[i] ?? null);
  return (
    <section className="g-card g-gst" aria-labelledby="gst-h" data-testid="guest-phones">
      <div className="g-gst-head">
        <div>
          <h3 className="g-h g-h3" id="gst-h">
            Guests&apos; phones
          </h3>
          <span className="g-c-tertiary g-s-sm">
            {reachable ? `${phones.length} of ${MAX_GUEST_PHONES} seats taken` : "A guest's phone can play along with the speakers"}
          </span>
        </div>
        {reachable && !inviting && (
          <button type="button" className="g-btn g-btn-primary g-btn-md" data-testid="guests-invite" onClick={() => setInviting(true)}>
            Invite guests
          </button>
        )}
      </div>
      {!loaded ? (
        <div className="g-gst-seats" aria-hidden="true">
          {seats.map((_, i) => (
            <span key={i} className="g-gst-seat g-skel" />
          ))}
        </div>
      ) : !reachable ? (
        <RemoteOff status={status} />
      ) : (
        <>
          <div className="g-gst-seats" role="list" aria-label="Seats">
            {seats.map((p, i) =>
              p ? (
                <button
                  key={p.id}
                  type="button"
                  role="listitem"
                  className="g-gst-seat"
                  data-state={p.inZone ? (playing ? "playing" : "ready") : "waiting"}
                  aria-pressed={selected === p.id}
                  style={{ "--g-hue": hueOf(p.name) } as CSSProperties}
                  title={`${p.name}: ${p.inZone ? "plays with the zone" : "joined, not in a zone yet"}`}
                  onClick={() => onPick(p.id)}
                  data-testid={`seat-${p.id}`}
                >
                  <span className="g-gst-seat-phone" aria-hidden="true">
                    <b>{p.name.slice(0, 1).toUpperCase()}</b>
                    <i />
                  </span>
                  <span className="g-gst-seat-name">{p.name}</span>
                  <span className="g-gst-seat-state">{p.inZone ? (playing ? "playing" : "in the zone") : "joined"}</span>
                </button>
              ) : (
                <span key={`free-${i}`} role="listitem" className="g-gst-seat" data-state="free" aria-label="A free seat">
                  <span className="g-gst-seat-phone" aria-hidden="true" />
                  <span className="g-gst-seat-name">free</span>
                </span>
              ),
            )}
          </div>
          {phones.some((p) => !p.inZone) && (
            <p className="g-c-tertiary g-s-sm g-gst-note">A phone that joined plays once it is in a zone: pick it to add it.</p>
          )}
          {links.length > 0 && (
            <div className="g-gst-links" aria-label="Links still open">
              <span className="g-label">Links still open</span>
              {links.map((d) => {
                const total = d.expires_at ? Math.max(1, d.expires_at - d.paired_at) : 0;
                const leftS = d.expires_at ? d.expires_at - now / 1000 : 0;
                return (
                  <div key={d.id} className="g-gst-linkrow" data-testid={`guest-link-${d.id}`}>
                    {d.expires_at ? (
                      <Countdown left={leftS} total={total} label={`${timeLeft(d.expires_at, now)} left`} />
                    ) : (
                      <span className="g-countdown" />
                    )}
                    <span className="g-gst-linkname">
                      <b>{d.name}</b>
                      <small>{d.expires_at ? `ends in ${timeLeft(d.expires_at, now)}` : "until revoked"}</small>
                    </span>
                    {revoking === d.id ? (
                      <span className="g-gst-row">
                        <span className="g-s-sm g-c-secondary">Phones on it stop playing.</span>
                        <button
                          type="button"
                          className="g-btn g-btn-sm g-btn-danger"
                          onClick={() =>
                            void act("remote.revoke", { id: d.id }, `The link for ${d.name} no longer works`).then(() => {
                              setRevoking("");
                              void load();
                            })
                          }
                        >
                          Revoke
                        </button>
                        <button type="button" className="g-btn g-btn-ghost g-btn-sm" onClick={() => setRevoking("")}>
                          Keep
                        </button>
                      </span>
                    ) : (
                      <button type="button" className="g-btn g-btn-ghost g-btn-sm" onClick={() => setRevoking(d.id)}>
                        Revoke
                      </button>
                    )}
                  </div>
                );
              })}
            </div>
          )}
          {inviting && (
            <div className="g-gst-drawer">
              <InviteFlow kinds={["speaker"]} onInvited={() => void load()} />
              <button type="button" className="g-btn g-btn-ghost g-btn-sm g-gst-close" onClick={() => setInviting(false)}>
                Done
              </button>
            </div>
          )}
          {!inviting && phones.length === 0 && links.length === 0 && (
            <p className="g-c-tertiary g-s-sm g-gst-note">No guests yet. Invite them: a guest scans a code and their phone takes a seat.</p>
          )}
        </>
      )}
    </section>
  );
}
