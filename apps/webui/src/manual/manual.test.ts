import { describe, expect, it } from "vitest";

import { GLOSSARY, MANUAL, type ManualNode } from "./manual.gen";

// Every element of a topic's tree, with its attributes.
function* elements(nodes: ManualNode[]): Generator<[string, Record<string, string>]> {
  for (const n of nodes) {
    if (typeof n === "string") continue;
    const [tag, attrs, ...kids] = n;
    yield [tag, attrs];
    yield* elements(kids);
  }
}
import { other, parseHash, search, textOf, topic, topicFor, VERSIONS } from "./topics";

// Every place in the app a "?" can open the manual from: the areas, Sound's tabs, Settings' sections.
const PLACES = [
  "home",
  "watch",
  "speakers",
  "sound",
  "sound/eq",
  "sound/listening",
  "sound/scenes",
  "sound/lip",
  "sound/source",
  "room",
  "tune",
  "settings",
  ...["appearance", "group", "engine", "profiles", "zones", "remote", "receivers", "mqtt", "keys", "outputs", "health", "config"].map(
    (s) => `settings/${s}`,
  ),
];

describe("the manual", () => {
  it("has a topic for every place in the app, in both versions", () => {
    for (const { value: v } of VERSIONS)
      for (const place of PLACES) {
        const named = MANUAL[v].some((t) => t.areas.includes(place));
        expect(named, `${v} has no topic for ${place}`).toBe(true);
        expect(topicFor(v, place).areas).toContain(place);
      }
  });

  it("has every topic in both versions, so each page links to its counterpart and back", () => {
    const ids = (v: "everyday" | "in-depth") => MANUAL[v].map((t) => t.id).sort();
    expect(ids("everyday")).toEqual(ids("in-depth"));
    for (const t of MANUAL.everyday) expect(topic(other("everyday"), t.id)?.id).toBe(t.id);
  });

  it("holds no inline styles, handlers or scripts (the daemon's CSP would block them) and only real places to go", () => {
    const places = new Set([...PLACES, "manual"]);
    for (const { value: v } of VERSIONS)
      for (const t of MANUAL[v]) {
        for (const [tag, attrs] of elements(t.nodes)) {
          expect(tag).not.toBe("script");
          for (const k of Object.keys(attrs)) expect(k === "style" || k.startsWith("on"), `${v}/${t.id} <${tag} ${k}>`).toBe(false);
          if (attrs.href) expect(attrs.href).toMatch(/^(#|https:\/\/)/);
        }
        for (const a of t.tries) expect(places.has(a), `${v}/${t.id} tries ${a}`).toBe(true);
        for (const a of t.areas) expect(places.has(a), `${v}/${t.id} names area ${a}`).toBe(true);
      }
  });

  it("defines every glossary term it uses", () => {
    for (const { value: v } of VERSIONS)
      for (const t of MANUAL[v])
        for (const [, attrs] of elements(t.nodes)) if (attrs["data-term"]) expect(GLOSSARY[attrs["data-term"]], attrs["data-term"]).toBeTruthy();
  });

  it("finds by title first, then by text, needing every word", () => {
    const hits = search("everyday", "lip");
    expect(hits[0]?.topic.id).toBe("lip-sync");
    expect(search("in-depth", "delay-locked loop").length).toBeGreaterThan(0);
    expect(search("everyday", "zzzz qqqq")).toEqual([]);
    expect(search("everyday", "codec bluetooth").every((h) => /codec/i.test(textOf(h.topic)))).toBe(true);
  });

  it("reads its own addresses", () => {
    expect(parseHash("#in-depth/room")).toEqual({ version: "in-depth", id: "room", heading: undefined });
    expect(parseHash("#everyday/room--measuring")).toEqual({ version: "everyday", id: "room", heading: "room--measuring" });
    expect(parseHash("#nope")).toBeNull();
  });
});

describe("the manual's figures and tips", () => {
  it("names only figures the page can draw", async () => {
    const { FIGURE_NAMES } = await import("./figureNames");
    const known = new Set<string>(FIGURE_NAMES);
    let seen = 0;
    for (const { value: v } of VERSIONS)
      for (const t of MANUAL[v])
        for (const [, attrs] of elements(t.nodes))
          if (attrs["data-figure"]) {
            seen++;
            expect(known.has(attrs["data-figure"]), `${v}/${t.id}: ${attrs["data-figure"]}`).toBe(true);
          }
    expect(seen).toBeGreaterThanOrEqual(18);
  });

  it("gives every callout an address of its own, and every tip a way to hide it", () => {
    const ids = new Set<string>();
    for (const { value: v } of VERSIONS)
      for (const t of MANUAL[v]) {
        const walk = (nodes: ManualNode[]) => {
          for (const n of nodes) {
            if (typeof n === "string") continue;
            const [tag, attrs, ...kids] = n;
            if (tag === "aside" && attrs["data-callout"]) {
              const key = `${v}:${attrs["data-callout"]}`;
              expect(ids.has(key), key).toBe(false);
              ids.add(key);
              const hides = kids.some((k) => typeof k !== "string" && k[0] === "button" && k[1].class === "m-callout-x");
              expect(hides, key).toBe((attrs.class ?? "").includes("m-tone-tip"));
            }
            walk(kids);
          }
        };
        walk(t.nodes);
      }
    expect(ids.size).toBeGreaterThan(0);
  });
});
