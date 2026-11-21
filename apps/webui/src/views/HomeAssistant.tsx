// Home Assistant through MQTT (P27): whether it is connected, and on the computer the broker to use. The
// password is not set here: it goes in the file mqtt-password next to the configuration, readable by its
// owner only. Changes take effect when the daemon starts again.
import { useCallback, useEffect, useState } from "react";

import { useHuysync } from "../api/HuysyncContext";
import {
  Badge,
  Button,
  Card,
  Heading,
  Switch,
  Text,
  TextInput,
} from "../ui/kit";

interface Status {
  enabled: boolean;
  connected: boolean;
  broker?: string;
  error?: string;
}
interface MqttConfig {
  enabled: boolean;
  host: string;
  port: number;
  user: string;
  node: string;
  discovery_prefix: string;
}

export function HomeAssistantCard() {
  const { call, act, computer } = useHuysync();
  const [status, setStatus] = useState<Status | null>(null);
  const [cfg, setCfg] = useState<MqttConfig | null>(null);
  const load = useCallback(async () => {
    try {
      setStatus((await call("mqtt.status", {})) as Status);
      if (computer)
        setCfg(
          ((await call("config.get", {})) as { mqtt?: MqttConfig }).mqtt ??
            null,
        );
    } catch {
      setStatus(null);
    }
  }, [call, computer]);
  useEffect(() => {
    void load();
    const t = window.setInterval(() => void load(), 5000);
    return () => window.clearInterval(t);
  }, [load]);
  return (
    <Card padding={5} data-testid="home-assistant">
      <div className="hs-panel-title">
        <Heading level={3}>Home Assistant</Heading>
        {status && (
          <Badge
            variant={
              status.connected
                ? "success"
                : status.enabled
                  ? "warning"
                  : "neutral"
            }
            label={
              status.connected
                ? `connected to ${status.broker ?? ""}`
                : status.enabled
                  ? "not connected"
                  : "off"
            }
          />
        )}
      </div>
      <Text color="secondary" size="sm">
        Volume, mute, scenes, zones, night mode, sleep, sync and batteries in
        Home Assistant, through an MQTT broker on your network.{" "}
        {status?.error ?? ""}
      </Text>
      {computer && cfg && (
        <div
          style={{
            display: "flex",
            flexDirection: "column",
            gap: 8,
            marginTop: 10,
          }}
        >
          <Switch
            label="Use an MQTT broker"
            value={cfg.enabled}
            onChange={(v) => setCfg({ ...cfg, enabled: v })}
            data-testid="mqtt-enabled"
          />
          <TextInput
            label="Broker"
            value={cfg.host}
            placeholder="homeassistant.local"
            onChange={(v) => setCfg({ ...cfg, host: v })}
          />
          <TextInput
            label="Port"
            value={String(cfg.port)}
            onChange={(v) => setCfg({ ...cfg, port: Number(v) || 1883 })}
          />
          <TextInput
            label="User"
            value={cfg.user}
            onChange={(v) => setCfg({ ...cfg, user: v })}
          />
          <Text color="secondary" size="sm">
            The password goes in the file mqtt-password beside the configuration
            (chmod 600). Saved settings apply when the daemon starts again.
          </Text>
          <Button
            label="Save"
            variant="primary"
            data-testid="mqtt-save"
            clickAction={async () =>
              void (await act(
                "config.set",
                { mqtt: cfg } as never,
                "saved: restart the daemon to use it",
              ))
            }
          />
        </div>
      )}
    </Card>
  );
}
