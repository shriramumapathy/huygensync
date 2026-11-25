// Room, as the board draws it. Measure the room: each speaker plays a short sweep in turn and the
// microphone times it (its lag is set from that); then a row per speaker, and Verify for one. Room
// correction: the same sweeps, heard for what the room does to each speaker's sound; a proposal flattens
// it (100 Hz to 10 kHz, at most +6 dB) and evens the levels; the switch applies it or puts it back;
// before and after drawn for the speaker picked. Beside them: which microphone (on a phone over HTTPS, the
// phone's own, at the seat), checking timing while music plays, and what was measured last.
import { useCallback, useEffect, useRef, useState } from "react";
import { Figure } from "../manual/figures";

import { DataTable } from "../ui/DataTable";
import { ProgressRing } from "../ui/Feedback";
import { useHuysync } from "../api/HuysyncContext";
import { outputName } from "../api/store";
import { Curve } from "../charts/Curve";
import { fitRange } from "../charts/scale";
import { Switch, Text } from "../ui/kit";
import { canMeasureHere, useSeatMic } from "./Seat";

interface ReportRow {
  id: string;
  ok: boolean;
  measured_ms?: number;
  error_ms?: number;
  spread_ms?: number;
  reason?: string;
}
interface Report {
  ok?: boolean;
  kind?: string;
  mic?: string;
  anchored?: boolean;
  anchor?: string;
  devices?: ReportRow[];
}
interface JobStatus {
  state: string;
  progress?: number;
  message?: string;
}
interface ProposalDevice {
  id: string;
  ok: boolean;
  reason?: string;
  hz?: number[];
  before_db?: number[];
  after_db?: number[];
  gain_db?: number;
  deviation_before_db?: number;
  deviation_after_db?: number;
}
type Mic = "computer" | "phone";

const finished = (s: string) =>
  s === "done" || s === "failed" || s === "cancelled";

export function Room() {
  const { call, act, events, state, computer } = useHuysync();
  const phoneHere = canMeasureHere(computer);
  const [mic, setMic] = useState<Mic>(phoneHere ? "phone" : "computer");
  const [report, setReport] = useState<Report | null>(null);
  const [proposal, setProposal] = useState<ProposalDevice[] | null>(null);
  const [calJob, setCalJob] = useState<number | null>(null);
  const [calStatus, setCalStatus] = useState<JobStatus | null>(null);
  const [roomJob, setRoomJob] = useState<number | null>(null);
  const [roomProgress, setRoomProgress] = useState(0);
  const [shown, setShown] = useState<string | null>(null);
  const seatJob = useRef<number | null>(null);

  const loadReport = useCallback(async () => {
    try {
      setReport((await call("calibration.report", {})) as Report);
    } catch {
      setReport(null);
    }
  }, [call]);
  const loadProposal = useCallback(async () => {
    try {
      setProposal(
        ((await call("room.proposal", {})) as { devices: ProposalDevice[] })
          .devices,
      );
    } catch {
      setProposal(null);
    }
  }, [call]);
  useEffect(() => {
    void loadReport();
    void loadProposal();
  }, [loadReport, loadProposal]);

  // The calibration job's own state, asked for directly: events may have been missed meanwhile.
  const poll = useCallback(async () => {
    if (calJob === null) return;
    try {
      const s = (await call("job.status", { job: calJob })) as JobStatus;
      setCalStatus(s);
      if (finished(s.state)) {
        setCalJob(null);
        void loadReport();
      }
    } catch {
      setCalJob(null);
    }
  }, [call, calJob, loadReport]);
  const last = events[0];
  useEffect(() => {
    if (!last) return;
    if (last.type === "calibration_applied") void loadReport();
    if (last.type === "room") void loadProposal();
    if (last.type === "job" && last.kind === "calibration") {
      if (
        calJob === null &&
        (last.state === "queued" || last.state === "running")
      )
        setCalJob(Number(last.job));
      if (Number(last.job) === calJob) void poll();
    }
    if (last.type === "job" && Number(last.job) === roomJob) {
      setRoomProgress(Number(last.progress ?? 0));
      if (finished(String(last.state))) setRoomJob(null);
    }
  }, [last, calJob, roomJob, loadReport, loadProposal, poll]);

  // On a phone: its microphone streams while the job runs, and stops when it ends.
  const seat = useSeatMic(async () => {
    const r = (await act(
      "calibration.start",
      { mic: "phone" },
      "measuring from here",
    )) as { job?: number } | null;
    if (!r?.job) throw new Error("not started");
    seatJob.current = r.job;
    setCalJob(r.job);
    setCalStatus({ state: "queued", progress: 0 });
  });
  const seatRoom = useSeatMic(async () => {
    const r = (await act("room.measure", { mic: "phone" })) as {
      job?: number;
    } | null;
    if (!r?.job) throw new Error("not started");
    seatJob.current = r.job;
    setRoomJob(r.job);
    setRoomProgress(0);
  });
  const stopSeat = seat.stop;
  const stopSeatRoom = seatRoom.stop;
  useEffect(() => {
    if (calJob === null && roomJob === null && seatJob.current !== null) {
      seatJob.current = null;
      stopSeat();
      stopSeatRoom();
    }
  }, [calJob, roomJob, stopSeat, stopSeatRoom]);

  const startTiming = async () => {
    if (mic === "phone") return seat.start();
    const r = (await act("calibration.start", {}, "measuring")) as {
      job?: number;
    } | null;
    if (r?.job) {
      setCalJob(r.job);
      setCalStatus({ state: "queued", progress: 0 });
    }
  };
  const startRoom = async () => {
    if (mic === "phone") return seatRoom.start();
    const r = (await act("room.measure", {})) as { job?: number } | null;
    if (r?.job) {
      setRoomJob(r.job);
      setRoomProgress(0);
    }
  };

  if (!state) return null;
  const members = state.group.members;
  const name = (id: string) => outputName(id, state.outputs[id]);
  const applied = state.group.room.applied;
  const measured = (proposal ?? []).filter(
    (d) => d.ok && d.hz && d.before_db && d.after_db,
  );
  const pick = measured.find((d) => d.id === shown) ?? measured[0];
  const range = pick
    ? fitRange([...(pick.before_db ?? []), ...(pick.after_db ?? [])])
    : null;
  const heal = state.group.self_heal;
  const seatError = seat.error || seatRoom.error;

  return (
    <div className="g-home">
      <div className="g-col">
        <section
          className="g-card g-pad"
          aria-label="Measure the room"
          data-testid="calibration"
        >
          <div className="g-eq-head">
            <span className="g-wide g-eq-title">Measure the room</span>
            <span className="g-c-tertiary g-s-sm">
              {report?.devices
                ? report.ok
                  ? "timing measured"
                  : "the last try failed"
                : "not measured yet"}
            </span>
          </div>
          {calJob === null ? (
            <>
              {!report?.devices && (
                <div className="g-app-fig" aria-hidden="true">
                  <Figure name="room" />
                </div>
              )}
              <Text color="secondary">
                Each speaker plays a short sweep in turn while the microphone
                listens; its lag is set from when the sweep arrives. It takes
                about 20 seconds.
              </Text>
              <div className="g-room-actions">
                <button
                  type="button"
                  className="g-btn g-btn-primary g-btn-big"
                  data-testid="calibrate"
                  disabled={roomJob !== null}
                  onClick={() => void startTiming()}
                >
                  Start measuring
                </button>
              </div>
            </>
          ) : (
            <div className="g-room-running g-room-progress" data-testid="calibration-progress">
              <ProgressRing value={calStatus?.progress ?? 0} size={84} label="Measuring the timing" />
              <div className="g-room-progress-text">
                <b>{calStatus?.message || "Measuring"}</b>
                <span className="g-c-tertiary g-s-sm">
                  Keep the room quiet. Everything else keeps working while this runs.
                </span>
              </div>
              <button
                type="button"
                className="g-btn g-btn-secondary g-btn-sm"
                onClick={() =>
                  void act(
                    "calibration.cancel",
                    { job: calJob },
                    "measuring stopped; what it changed is put back",
                  )
                }
              >
                Stop
              </button>
            </div>
          )}
          <DataTable
            label="Timing of each speaker"
            data-testid="room-timing"
            rows={members}
            rowKey={(id) => id}
            columns={[
              {
                key: "name",
                label: "Speaker",
                width: "minmax(0, 1.6fr)",
                cell: (id) => <span className="g-room-name">{name(id)}</span>,
                sortBy: (id) => name(id),
              },
              {
                key: "lag",
                label: "Lag",
                width: "minmax(5.5em, 0.7fr)",
                numeric: true,
                cell: (id) => {
                  const row = report?.devices?.find((d) => d.id === id);
                  return row?.ok ? `${(row.measured_ms ?? 0).toFixed(1)} ms` : "–";
                },
                sortBy: (id) => report?.devices?.find((d) => d.id === id)?.measured_ms ?? -1,
              },
              {
                key: "spread",
                label: "Spread",
                width: "minmax(5.5em, 0.7fr)",
                numeric: true,
                optional: true,
                cell: (id) => {
                  const row = report?.devices?.find((d) => d.id === id);
                  return row?.ok ? `${(row.spread_ms ?? 0).toFixed(2)} ms` : "–";
                },
              },
              {
                key: "result",
                label: "Result",
                width: "minmax(0, 1.3fr)",
                optional: true,
                cell: (id) => {
                  const row = report?.devices?.find((d) => d.id === id);
                  const text = row
                    ? row.ok
                      ? report?.kind === "verify"
                        ? `off by ${(row.error_ms ?? 0).toFixed(2)} ms`
                        : "set"
                      : row.reason || "failed"
                    : "not measured";
                  return <span className={row && !row.ok ? "g-c-warn" : "g-c-secondary"}>{text}</span>;
                },
              },
              {
                key: "verify",
                label: "",
                width: "auto",
                cell: (id) => (
                  <button
                    type="button"
                    className="g-btn g-btn-ghost g-btn-sm"
                    disabled={calJob !== null}
                    onClick={() =>
                      void act("calibration.verify", { id }, `checking ${name(id)}`).then((r) => {
                        const j = (r as { job?: number } | null)?.job;
                        if (j) {
                          setCalJob(j);
                          setCalStatus({ state: "queued", progress: 0 });
                        }
                      })
                    }
                  >
                    Verify
                  </button>
                ),
              },
            ]}
          />
          {report?.mic === "phone" && (
            <Text color="tertiary" size="sm">
              {report.anchored
                ? `Measured at the seat; set against ${name(report.anchor ?? "")}, whose delay was known.`
                : "Measured at the seat. No speaker had a known delay, so lip sync keeps its previous figure."}
            </Text>
          )}
        </section>

        <section
          className="g-card g-pad"
          aria-label="Room correction"
          data-testid="room"
        >
          <div className="g-eq-head">
            <span className="g-wide g-eq-title">Room correction</span>
            <span className="g-c-tertiary g-s-sm">
              evens out what the room adds
            </span>
            <span className="g-eq-on">
              <Switch
                label="On"
                value={applied}
                onChange={(on) =>
                  void (on
                    ? act("room.apply", {}, "room correction applied")
                    : act("room.undo", {}, "put back as it was"))
                }
                data-testid="room-on"
              />
            </span>
          </div>
          {roomJob !== null ? (
            <div className="g-room-running g-room-progress">
              <ProgressRing value={roomProgress} size={84} label="Measuring the room" />
              <div className="g-room-progress-text">
                <b>Measuring the room</b>
                <span className="g-c-tertiary g-s-sm">
                  Each speaker plays a sweep in turn. Everything else keeps working while this runs.
                </span>
              </div>
              <button
                type="button"
                className="g-btn g-btn-secondary g-btn-sm"
                onClick={() =>
                  void act("job.cancel", { job: roomJob }, "measuring stopped")
                }
              >
                Stop
              </button>
            </div>
          ) : (
            <div className="g-room-actions">
              <button
                type="button"
                className="g-btn g-btn-secondary g-btn-md"
                data-testid="room-measure"
                disabled={calJob !== null}
                onClick={() => void startRoom()}
              >
                {proposal ? "Measure again" : "Measure the room's sound"}
              </button>
              <Text color="tertiary" size="sm">
                The proposal flattens 100 Hz to 10 kHz (boosting at most 6 dB)
                and turns the louder speakers down to match.
              </Text>
            </div>
          )}
          {pick && range ? (
            <>
              <div className="g-chips" role="radiogroup" aria-label="Drawn for">
                {measured.map((d) => (
                  <button
                    key={d.id}
                    type="button"
                    role="radio"
                    className="g-chip"
                    aria-checked={d.id === pick.id}
                    onClick={() => setShown(d.id)}
                  >
                    {name(d.id)}
                  </button>
                ))}
              </div>
              <div
                className="g-eq-curve g-thin"
                data-testid={`room-${pick.id}`}
              >
                <Curve
                  ariaLabel={`what the room does to ${name(pick.id)}, and with correction`}
                  top={range.top}
                  bottom={range.bottom}
                  height={180}
                  series={[
                    {
                      hz: pick.hz!,
                      db: pick.before_db!,
                      color: "var(--g-ink-3)",
                      label: "Measured",
                      dashed: true,
                    },
                    {
                      hz: pick.hz!,
                      db: pick.after_db!,
                      color: "var(--g-acc)",
                      label: "With correction",
                    },
                  ]}
                />
              </div>
              <div className="g-meta-list">
                <div>
                  <span>Unevenness</span>
                  <b className="g-num">{`±${(pick.deviation_before_db ?? 0).toFixed(1)} → ±${(pick.deviation_after_db ?? 0).toFixed(1)} dB`}</b>
                </div>
                <div>
                  <span>Level</span>
                  <b className="g-num">{`${(pick.gain_db ?? 0).toFixed(1)} dB`}</b>
                </div>
              </div>
            </>
          ) : (
            proposal !== null &&
            proposal.length > 0 && (
              <Text color="tertiary" size="sm">
                {`Not measured: ${proposal.map((d) => `${name(d.id)} (${d.reason ?? "no result"})`).join(", ")}`}
              </Text>
            )
          )}
        </section>
      </div>

      <aside className="g-card g-inspector" aria-label="Microphone">
        <span className="g-label">Microphone</span>
        <div className="g-chips" role="radiogroup" aria-label="Microphone">
          <button
            type="button"
            role="radio"
            className="g-chip"
            aria-checked={mic === "computer"}
            onClick={() => setMic("computer")}
          >
            The computer&apos;s
          </button>
          <button
            type="button"
            role="radio"
            className="g-chip"
            aria-checked={mic === "phone"}
            disabled={!phoneHere}
            data-testid="room-seat"
            onClick={() => setMic("phone")}
          >
            This phone, at the seat
          </button>
        </div>
        <Text color="tertiary" size="sm">
          {seatError ||
            (phoneHere
              ? "Sit where you listen and hold the phone still."
              : "Hold the microphone where you usually listen. To measure at the seat, open this page on a paired phone over HTTPS.")}
        </Text>
        <span className="g-label g-insp-label">While music plays</span>
        <Switch
          label="Check timing quietly (the microphone listens)"
          value={heal?.enabled ?? false}
          onChange={(v) => void act("group.configure", { self_heal: v })}
        />
        <Text color="tertiary" size="sm">
          {heal?.listening
            ? `Listening to ${name(heal.listening)} now.`
            : heal?.last
              ? `Last: ${name(heal.last.id)}, ${heal.last.corrected_ms !== undefined ? `corrected by ${heal.last.corrected_ms.toFixed(1)} ms` : (heal.last.reason ?? "fine")}.`
              : "Nothing checked yet."}
        </Text>
        <span className="g-label g-insp-label">Earlier measurements</span>
        <div className="g-meta-list">
          <div>
            <span>Timing</span>
            <b>
              {report?.devices
                ? `${report.kind === "verify" ? "a check" : "all speakers"}, ${report.mic === "phone" ? "at the seat" : "computer"}, ${report.ok ? "fine" : "failed"}`
                : "none"}
            </b>
          </div>
          <div>
            <span>The room&apos;s sound</span>
            <b>
              {proposal
                ? `${measured.length} of ${proposal.length} speakers${applied ? ", applied" : ""}`
                : "none"}
            </b>
          </div>
        </div>
      </aside>
    </div>
  );
}
