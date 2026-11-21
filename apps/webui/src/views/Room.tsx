// Room correction: measure every speaker at the listening position, see each one before and after the
// proposed equaliser, apply it, compare, undo.
import { useCallback, useEffect, useRef, useState } from "react";
import {
  Badge,
  Banner,
  Button,
  Card,
  Heading,
  ProgressBar,
  Text,
} from "../ui/kit";

import { useHuysync } from "../api/HuysyncContext";
import { outputName } from "../api/store";
import { Curve } from "../charts/Curve";
import { fitRange } from "../charts/scale";
import { CalibrationCard } from "./Calibration";
import { canMeasureHere, useSeatMic } from "./Seat";

interface ProposalDevice {
  id: string;
  ok: boolean;
  reason?: string;
  hz?: number[];
  before_db?: number[];
  after_db?: number[];
  gain_db?: number;
  eq?: unknown[];
  deviation_before_db?: number;
  deviation_after_db?: number;
}

export function Room() {
  const { call, act, events, state, computer } = useHuysync();
  const [proposal, setProposal] = useState<ProposalDevice[] | null>(null);
  const [job, setJob] = useState<number | null>(null);
  const [progress, setProgress] = useState(0);
  const seatJob = useRef<number | null>(null);
  const seat = useSeatMic(async () => {
    const r = (await act("room.measure", { mic: "phone" })) as {
      job?: number;
    } | null;
    if (!r?.job) throw new Error("not started");
    seatJob.current = r.job;
    setJob(r.job);
    setProgress(0);
  });
  const stopSeat = seat.stop;
  useEffect(() => {
    if (job === null && seatJob.current !== null) {
      seatJob.current = null;
      stopSeat();
    }
  }, [job, stopSeat]);
  const load = useCallback(async () => {
    try {
      setProposal(
        ((await call("room.proposal", {})) as { devices: ProposalDevice[] })
          .devices,
      );
    } catch {
      setProposal(null);
    }
  }, [call]);
  useEffect(() => void load(), [load]);
  const last = events[0];
  useEffect(() => {
    if (!last) return;
    if (last.type === "room") void load();
    if (last.type === "job" && last.job === job) {
      setProgress(Number(last.progress ?? 0));
      if (
        last.state === "done" ||
        last.state === "failed" ||
        last.state === "cancelled"
      )
        setJob(null);
    }
  }, [last, job, load]);
  return (
    <div className="hs-grid">
      <CalibrationCard />
      <Card padding={5} className="hs-wide">
        <div className="hs-panel-title">
          <Heading level={3}>Room correction</Heading>
          <div className="hs-row">
            {state?.group.room.applied && (
              <Badge variant="success" label="applied" />
            )}
            <Button
              label="Measure the room"
              variant="primary"
              isLoading={job !== null}
              data-testid="room-measure"
              clickAction={async () => {
                const r = (await act("room.measure", {})) as {
                  job?: number;
                } | null;
                if (r?.job) {
                  setJob(r.job);
                  setProgress(0);
                }
              }}
            />
            {job !== null && (
              <Button
                label="Stop"
                variant="ghost"
                clickAction={async () =>
                  void (await act("job.cancel", { job }, "measurement stopped"))
                }
              />
            )}
            {canMeasureHere(computer) && (
              <Button
                label={
                  seat.phase === "idle" || seat.phase === "error"
                    ? "Measure from here"
                    : "Measuring…"
                }
                variant="secondary"
                isLoading={seat.phase !== "idle" && seat.phase !== "error"}
                data-testid="room-seat"
                clickAction={seat.start}
              />
            )}
            <Button
              label="Apply"
              variant="secondary"
              isDisabled={!proposal}
              clickAction={async () =>
                void (await act("room.apply", {}, "room correction applied"))
              }
            />
            <Button
              label="Undo"
              variant="ghost"
              isDisabled={!state?.group.room.applied}
              clickAction={async () =>
                void (await act("room.undo", {}, "put back"))
              }
            />
          </div>
        </div>
        <Text color="secondary">
          Put the laptop where you listen. Each speaker plays a short sweep; the
          microphone hears what the room does to it. The proposal flattens 100
          Hz to 10 kHz (boosting at most 6 dB) and turns the louder speakers
          down to match.
        </Text>
        {job !== null && (
          <div style={{ marginTop: 12 }}>
            <ProgressBar
              label="Measuring"
              value={progress * 100}
              max={100}
              hasValueLabel
            />
          </div>
        )}
        {!proposal && job === null && (
          <div style={{ marginTop: 12 }}>
            <Banner
              status="info"
              title="Not measured yet"
              description="Measure the room to see a proposal."
            />
          </div>
        )}
      </Card>
      {proposal?.map((d) => {
        if (!d.ok || !d.hz || !d.before_db || !d.after_db) {
          return (
            <Card key={d.id} padding={4}>
              <Heading level={4}>
                {outputName(d.id, state?.outputs[d.id])}
              </Heading>
              <Text color="secondary">{`Not measured: ${d.reason ?? "unknown"}`}</Text>
            </Card>
          );
        }
        const range = fitRange([...d.before_db, ...d.after_db]);
        return (
          <Card key={d.id} padding={4} data-testid={`room-${d.id}`}>
            <div className="hs-panel-title">
              <Heading level={4}>
                {outputName(d.id, state?.outputs[d.id])}
              </Heading>
              <div className="hs-row">
                <Badge
                  variant="neutral"
                  label={`±${(d.deviation_before_db ?? 0).toFixed(1)} → ±${(d.deviation_after_db ?? 0).toFixed(1)} dB`}
                />
                <Badge
                  variant="info"
                  label={`${(d.gain_db ?? 0).toFixed(1)} dB`}
                />
              </div>
            </div>
            <Curve
              ariaLabel={`room response of ${d.id}`}
              top={range.top}
              bottom={range.bottom}
              height={180}
              series={[
                {
                  hz: d.hz,
                  db: d.before_db,
                  color: "var(--g-text-3)",
                  label: "before",
                  dashed: true,
                },
                {
                  hz: d.hz,
                  db: d.after_db,
                  color: "var(--g-ok)",
                  label: "after",
                },
              ]}
            />
          </Card>
        );
      })}
    </div>
  );
}
