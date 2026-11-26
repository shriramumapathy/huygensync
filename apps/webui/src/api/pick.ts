// "Choose a file…": the daemon opens the desktop's file chooser (xdg-desktop-portal) on Linux; inside the
// Windows app, Windows' own dialog opens in the app (src/api/bridge.ts). Either way: the path chosen, or an
// error whose kind is "cancelled" (nothing chosen) or "unavailable" (no chooser here).
import { shellPickFile, webview } from "./bridge";
import type { Methods } from "./methods.gen";

type Call = (method: "source.pick_file", params: Methods["source.pick_file"]) => Promise<unknown>;

export async function pickFile(call: Call, kind: "audio" | "video"): Promise<string> {
  if (webview()) {
    const path = await shellPickFile(kind);
    if (path) return path;
    throw Object.assign(new Error("nothing chosen"), { kind: "cancelled" });
  }
  const r = (await call("source.pick_file", { kind })) as { path: string };
  return r.path;
}
