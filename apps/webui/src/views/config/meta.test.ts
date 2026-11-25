import { describe, expect, it } from "vitest";

import { fieldMeta, isChanged, readField, SECTIONS, toToml } from "./meta";

describe("the settings editor's rules", () => {
  it("reads numbers within their range, and says why not", () => {
    const port = SECTIONS.api!.fields.http_port!;
    expect(readField(port, "8080")).toEqual({ value: 8080 });
    expect(readField(port, "70000")).toEqual({ error: "Between 0 and 65535" });
    expect(readField(port, "80.5")).toEqual({ error: "A whole number" });
    expect(readField(port, "")).toEqual({ error: "A number is needed" });
    expect(readField(SECTIONS.engine!.fields.latency_ms!, "")).toEqual({ value: null }); // unset stays unset
  });

  it("reads switches and choices", () => {
    expect(readField(SECTIONS.group!.fields.auto_join!, "false")).toEqual({ value: false });
    expect(readField(SECTIONS.group!.fields.start_source!, "none")).toEqual({ value: "none" });
    expect("error" in readField(SECTIONS.group!.fields.start_source!, "radio")).toBe(true);
  });

  it("knows a value changed from a fresh install", () => {
    const f = SECTIONS.group!.fields.start_source!;
    expect(isChanged(f, "loopback")).toBe(false);
    expect(isChanged(f, "none")).toBe(true);
  });

  it("types a setting it has no words for from its value", () => {
    expect(fieldMeta("future", "flag", true).kind.type).toBe("bool");
    expect(fieldMeta("future", "count", 3).kind.type).toBe("number");
    expect(fieldMeta("future", "name", "x").kind.type).toBe("text");
  });

  it("writes the file as TOML", () => {
    const t = toToml({ schema: 2, api: { http: false, socket: "" }, names: { "bluealsa:AA": "Kitchen" } });
    expect(t).toBe('schema = 2\n\n[api]\nhttp = false\nsocket = ""\n\n[names]\n"bluealsa:AA" = "Kitchen"');
  });
});
