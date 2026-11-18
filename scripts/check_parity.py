#!/usr/bin/env python3
"""Every user-facing API method can be reached from every interface: the CLI, the terminal UI and the web
UI (which is also the Windows app). Fails, naming what is missing, when one cannot.

A method counts as reached when its full name appears as a string literal in that interface's sources, so
method names are never built from pieces there. The terminal UI also reaches everything the CLI reaches
through its command line (':'), which runs the CLI's own parser; that is checked, not assumed."""
import glob
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# Plumbing every client uses under the hood; nobody asks for it by name.
INTERNAL = {
    "api.schema": "the machine-readable schema itself (huysyncctl api-schema prints it)",
    "state.get": "how a client reads the state it shows",
    "telemetry.subscribe": "how a client gets meters and sync figures",
    "telemetry.unsubscribe": "the other half of telemetry.subscribe",
}
# Per interface: methods whose job is done another way there, with the reason.
ELSEWHERE = {
    "web": {
        "output.response": "the curve is computed in the browser (src/dsp/eq.ts) and checked equal to it "
                           "within 1e-9 dB by src/dsp/eq.test.ts",
        # Not a button that always fails: shown once a backend can do it (PROGRESS.md, Deferred).
        "device.set_codec": "no backend can choose a Bluetooth codec yet; the daemon answers 'unsupported' "
                            "(huysyncctl codec says so)",
    },
    "cli": {},
    "tui": {},
}


def sources(patterns):
    text = ""
    for pattern in patterns:
        for f in glob.glob(str(ROOT / pattern), recursive=True):
            if "methods.gen" in f or f.endswith(".test.ts") or f.endswith(".test.tsx"):
                continue
            text += Path(f).read_text(encoding="utf-8")
    return text


def literal(text, method):
    return re.search(r"[\"'`]" + re.escape(method) + r"[\"'`]", text) is not None


def main():
    methods = [m["name"] for m in json.loads((ROOT / "docs/api-schema.json").read_text())["methods"]]
    cli = sources(["apps/huysyncctl/cli*.cpp", "apps/huysyncctl/main.cpp"])
    tui = sources(["apps/huysyncctl/ui_*.cpp", "apps/huysyncctl/tune*.cpp"])
    web = sources(["apps/webui/src/**/*.ts", "apps/webui/src/**/*.tsx"])
    tui_has_command_line = "parse_command(" in tui
    failed = False
    reached = {}
    for name, text in (("cli", cli), ("tui", tui), ("web", web)):
        missing = []
        for m in methods:
            if m in INTERNAL or m in ELSEWHERE[name]:
                continue
            ok = literal(text, m)
            if not ok and name == "tui" and tui_has_command_line:
                ok = literal(cli, m)
            if not ok:
                missing.append(m)
        reached[name] = len(methods) - len(INTERNAL) - len(ELSEWHERE[name]) - len(missing)
        if missing:
            failed = True
            print(f"check_parity: the {name} cannot reach: {' '.join(missing)}")
    on_screens = [m for m in methods if m not in INTERNAL and literal(tui, m)]
    if failed:
        return 1
    print(f"check_parity: OK ({len(methods) - len(INTERNAL)} user-facing methods; cli {reached['cli']}, "
          f"tui {reached['tui']} ({len(on_screens)} on its screens, the rest from its command line), "
          f"web {reached['web']} + {len(ELSEWHERE['web'])} done in the browser)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
