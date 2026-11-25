import { describe, expect, it } from "vitest";

import { blocks, frontMatter, inline } from "./gen-manual.mjs";

describe("the manual's Markdown", () => {
  it("escapes what it does not mean as markup, inside code too", () => {
    expect(inline("a <b> & `x<y>`")).toBe("a &lt;b&gt; &amp; <code>x&lt;y&gt;</code>");
    expect(inline("**bold** and *it*")).toBe("<strong>bold</strong> and <em>it</em>");
  });
  it("links within the manual, and only to https outside it", () => {
    expect(inline("[Room](#room)")).toContain('data-topic="room"');
    expect(inline("[x](https://example.org)")).toContain('rel="noreferrer"');
    expect(() => inline("[x](javascript:alert(1))", { file: "t" })).toThrow();
  });
  it("marks glossary terms and live figures", () => {
    expect(inline("the [[Lag]]")).toContain('data-term="lag"');
    expect(inline("{live:spread}")).toContain('data-live="spread"');
    expect(() => inline("{live:nope}", { file: "t" })).toThrow();
  });
  it("reads headings, lists, tables, code, callouts and try buttons", () => {
    const bs = blocks(
      "## Head\n\nPara one\nstill one\n\n- a\n- b\n\n| A | B |\n|---|---|\n| 1 | 2 |\n\n```sh\nhuysyncctl status\n```\n\n> Tip: Do this.\n\n:::try room Go:::\n",
      "t",
    );
    expect(bs.map((b) => b.kind)).toEqual(["h2", "p", "ul", "table", "code", "callout", "try"]);
    expect(bs[1].text).toBe("Para one still one");
    expect(bs[3].rows).toEqual([["1", "2"]]);
    expect(bs[4].lang).toBe("sh");
  });
  it("needs its front matter", () => {
    expect(() => frontMatter("no", "t")).toThrow();
    const fm = frontMatter("---\ntitle: T\nsummary: S\nareas: a, b/c\norder: 2\n---\nBody", "t");
    expect(fm.areas).toEqual(["a", "b/c"]);
    expect(fm.body).toBe("Body");
  });
});

describe("the manual's element tree", () => {
  it("reads back what the generator writes, text unescaped, and refuses anything else", async () => {
    const { toNodes } = await import("./gen-manual.mjs");
    expect(toNodes('<p>a &amp; <code>x&lt;y</code></p>')).toEqual([["p", {}, "a & ", ["code", {}, "x<y"]]]);
    expect(toNodes('<a class="m-link" href="#room">R</a>')).toEqual([["a", { class: "m-link", href: "#room" }, "R"]]);
    expect(() => toNodes("<script>x</script>")).toThrow();
    expect(() => toNodes("<p><b>x</p>")).toThrow();
  });
});
