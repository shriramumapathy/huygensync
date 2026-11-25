#!/usr/bin/env python3
"""Every user-facing API method can be reached from every interface: the CLI, the terminal UI and the web
UI (which is also the Windows app). Fails, naming what is missing, when one cannot.

A method counts as reached when its full name appears as a string literal in that interface's sources, so
method names are never built from pieces there. Since U10 the terminal UI's command line (':', the CLI's
own parser) no longer counts: every method has a screen, a key or a form of its own there."""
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
        "system.web_url": "the page's own address: it is what this method gives to the CLI and the tray",
    },
    "cli": {
        "source.pick_file": "a terminal names the file: `huysyncctl source select file path=FILE` (with the "
                            "shell's own completion); the dialog is for the pointer",
    },
    "tui": {
        "source.pick_file": "the terminal interface's file form takes the path, as the CLI does",
    },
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
    failed = False
    reached = {}
    for name, text in (("cli", cli), ("tui", tui), ("web", web)):
        missing = []
        for m in methods:
            if m in INTERNAL or m in ELSEWHERE[name]:
                continue
            ok = literal(text, m)
            if not ok:
                missing.append(m)
        reached[name] = len(methods) - len(INTERNAL) - len(ELSEWHERE[name]) - len(missing)
        if missing:
            failed = True
            print(f"check_parity: the {name} cannot reach: {' '.join(missing)}")
    if failed:
        return 1
    print(f"check_parity: OK ({len(methods) - len(INTERNAL)} user-facing methods; cli {reached['cli']}, "
          f"tui {reached['tui']} (screens, keys and forms; ':' not counted), "
          f"web {reached['web']} + {len(ELSEWHERE['web'])} done in the browser)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
