// Latency calibration: every output plays a short sweep, the microphone times its arrival, and each
// output's delay is set from it. Start, stop, follow the job, read the last report, verify one output.
import { useCallback, useEffect, useRef, useState } from "react";
import { Badge, Button, Card, Heading, ProgressBar, Text } from "../ui/kit";

import { useHuysync } from "../api/HuysyncContext";
import { outputName } from "../api/store";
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

export function CalibrationCard() {
  const { call, act, events, state, computer } = useHuysync();
  const [report, setReport] = useState<Report | null>(null);
  const [job, setJob] = useState<number | null>(null);
  const seatJob = useRef<number | null>(null);
  const [status, setStatus] = useState<JobStatus | null>(null);
  const load = useCallback(async () => {
    try {
      setReport((await call("calibration.report", {})) as Report);
    } catch {
      setReport(null);
    }
  }, [call]);
  useEffect(() => void load(), [load]);
  // The job's own state, asked for directly: events may have been missed while the page was away.
  const poll = useCallback(async () => {
    if (job === null) return;
    try {
      const s = (await call("job.status", { job })) as JobStatus;
      setStatus(s);
      if (s.state !== "queued" && s.state !== "running") {
        setJob(null);
        void load();
      }
    } catch {
      setJob(null);
    }
  }, [call, job, load]);
  const last = events[0];
  useEffect(() => {
    if (!last) return;
    if (last.type === "calibration_applied") void load();
    if (last.type === "job" && last.kind === "calibration") {
      if (job === null && (last.state === "queued" || last.state === "running"))
        setJob(Number(last.job));
      if (Number(last.job) === job) void poll();
    }
  }, [last, job, load, poll]);
  const started = (r: unknown) => {
    const id = (r as { job?: number } | null)?.job;
    if (id) {
      setJob(id);
      setStatus({ state: "queued", progress: 0 });
    }
    return id ?? null;
  };
  const seat = useSeatMic(async () => {
    seatJob.current = started(
      await act("calibration.start", { mic: "phone" }, "measuring from here"),
    );
    if (seatJob.current === null) throw new Error("not started");
  });
  const stopSeat = seat.stop;
  useEffect(() => {
    // The phone stops listening when its measurement ends.
    if (job === null && seatJob.current !== null) {
      seatJob.current = null;
      stopSeat();
    }
  }, [job, stopSeat]);
  const members = state?.group.members ?? [];
  return (
    <Card padding={5} className="hs-wide" data-testid="calibration">
      <div className="hs-panel-title">
        <Heading level={3}>Latency calibration</Heading>
        <div className="hs-row">
          {report?.devices && (
            <Badge
              variant={report.ok ? "success" : "warning"}
              label={report.ok ? "last run succeeded" : "last run failed"}
            />
          )}
          <Button
            label="Measure latencies"
            variant="primary"
            isLoading={job !== null}
            data-testid="calibrate"
            clickAction={async () =>
              started(await act("calibration.start", {}, "calibration started"))
            }
          />
          <Button
            label="Stop"
            variant="ghost"
            isDisabled={job === null}
            clickAction={async () => {
              if (job !== null)
                await act("calibration.cancel", { job }, "calibration stopped");
            }}
          />
        </div>
      </div>
      <Text color="secondary">
        Each output plays a short sweep; the microphone times when it arrives,
        and its delay is set from that.
      </Text>
      {canMeasureHere(computer) && (
        <div className="hs-row" style={{ marginTop: 12 }} data-testid="seat">
          <Button
            label={
              seat.phase === "idle" || seat.phase === "error"
                ? "Measure from here"
                : seat.phase === "listening"
                  ? "Listening…"
                  : "Measuring…"
            }
            variant="secondary"
            isLoading={seat.phase !== "idle" && seat.phase !== "error"}
            clickAction={seat.start}
          />
          <Text color="secondary" size="sm">
            {seat.error ||
              "Sit where you listen and hold the phone still; its microphone times each speaker at your seat."}
          </Text>
        </div>
      )}
      {report?.mic === "phone" && (
        <Text color="secondary" size="sm">
          {report.anchored
            ? `Measured at the seat; set against ${outputName(report.anchor ?? "", state?.outputs[report.anchor ?? ""])}, whose delay was known.`
            : "Measured at the seat. No output had a known delay, so lip-sync keeps its previous figure."}
        </Text>
      )}
      {job !== null && (
        <div style={{ marginTop: 12 }}>
          <ProgressBar
            label={status?.message || "Measuring"}
            value={(status?.progress ?? 0) * 100}
            max={100}
            hasValueLabel
          />
        </div>
      )}
      <div style={{ marginTop: 12 }}>
        {members.map((id) => {
          const row = report?.devices?.find((d) => d.id === id);
          return (
            <div
              key={id}
              className="hs-row"
              style={{ justifyContent: "space-between", padding: "6px 0" }}
            >
              <div className="hs-row">
                <Text weight="semibold">
                  {outputName(id, state?.outputs[id])}
                </Text>
                {row ? (
                  row.ok ? (
                    <Text
                      color="secondary"
                      size="sm"
                    >{`${(row.measured_ms ?? 0).toFixed(1)} ms, error ${(row.error_ms ?? 0).toFixed(2)} ms, spread ${(row.spread_ms ?? 0).toFixed(2)} ms`}</Text>
                  ) : (
                    <Badge variant="warning" label={row.reason || "failed"} />
                  )
                ) : (
                  <Text color="secondary" size="sm">
                    not measured
                  </Text>
                )}
              </div>
              <Button
                label="Verify"
                size="sm"
                variant="secondary"
                isDisabled={job !== null}
                clickAction={async () =>
                  started(
                    await act("calibration.verify", { id }, `verifying ${id}`),
                  )
                }
              />
            </div>
          );
        })}
      </div>
    </Card>
  );
}
