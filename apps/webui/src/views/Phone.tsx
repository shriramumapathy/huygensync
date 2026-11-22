// The phone's two own tabs (U7), beside Now, Speakers and Sound. Send: what a phone's browser can send,
// said plainly: playing the group's sound on this phone takes a guest link the computer makes (a paired
// phone may not make one), and sending this phone's own sound or its microphone into the group needs the
// Android app, which is not built yet. More: the rest of the setup (Room, Tune by ear, Settings), the
// computer this phone is connected to, and what HuygenSync is.
import { useHuysync } from "../api/HuysyncContext";
import { Text } from "../ui/kit";
import { useNav } from "./nav";

export const MORE_AREAS = [
  { value: "room", label: "Room", note: "Measure timing and the room's sound" },
  {
    value: "tune",
    label: "Tune by ear",
    note: "Line two speakers up by listening",
  },
  {
    value: "settings",
    label: "Settings",
    note: "Appearance, zones, phone remote and more",
  },
] as const;

export function Send() {
  const { computer } = useHuysync();
  const go = useNav();
  return (
    <div className="g-cards" data-testid="send">
      <section className="g-card g-pad" aria-label="Play on this phone">
        <span className="g-wide g-eq-title">Play on this phone</span>
        <Text color="secondary">
          This phone becomes one of the speakers, in time with the others.
        </Text>
        <Text color="tertiary" size="sm">
          {computer
            ? "Make a guest link under Speakers, Guests' phones, and open it on the phone."
            : "On the computer, make a guest link under Speakers, Guests' phones, and open it here. A paired phone may not make one itself."}
        </Text>
        {computer && (
          <button
            type="button"
            className="g-btn g-btn-secondary g-btn-md"
            onClick={() => go("speakers")}
          >
            Open Speakers
          </button>
        )}
      </section>
      <section className="g-card g-pad" aria-label="Send this phone's sound">
        <span className="g-wide g-eq-title">Send this phone&apos;s sound</span>
        <Text color="secondary">
          What the phone plays, out of every speaker.
        </Text>
        <Text color="tertiary" size="sm">
          Needs the HuygenSync Android app, which is not built yet: a browser
          cannot capture what other apps play.
        </Text>
      </section>
      <section className="g-card g-pad" aria-label="This phone's microphone">
        <span className="g-wide g-eq-title">This phone&apos;s microphone</span>
        <Text color="secondary">
          Measures from your seat: in Room, choose this phone (over HTTPS).
        </Text>
        <Text color="tertiary" size="sm">
          Into the speakers, for a talk or karaoke: needs the Android app too.
        </Text>
        <button
          type="button"
          className="g-btn g-btn-secondary g-btn-md"
          onClick={() => go("room")}
        >
          Open Room
        </button>
      </section>
    </div>
  );
}

export function More() {
  const { connection, computer } = useHuysync();
  const go = useNav();
  return (
    <div className="g-col" data-testid="more">
      <section className="g-card g-pad" aria-label="More">
        {MORE_AREAS.map((a) => (
          <button
            key={a.value}
            type="button"
            className="g-more-row"
            data-testid={`more-${a.value}`}
            onClick={() => go(a.value)}
          >
            <span className="g-ri-name">
              <span>{a.label}</span>
              <span className="g-c-tertiary g-s-sm">{a.note}</span>
            </span>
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
              <path d="m9 6 6 6-6 6" />
            </svg>
          </button>
        ))}
      </section>
      <section className="g-card g-pad" aria-label="Computer">
        <span className="g-label">Computer</span>
        <span className="g-ri-name">
          <span>
            {typeof location === "undefined" ? "" : location.hostname}
          </span>
          <span className="g-c-tertiary g-s-sm">
            {`${connection === "open" ? "Connected" : "Not connected"}${computer ? ", on this computer" : ", over Wi-Fi"}`}
          </span>
        </span>
      </section>
      <section className="g-card g-pad" aria-label="About">
        <span className="g-wide g-eq-title">HuygenSync</span>
        <Text color="tertiary" size="sm">
          An odd sympathy between speakers.
        </Text>
      </section>
    </div>
  );
}
