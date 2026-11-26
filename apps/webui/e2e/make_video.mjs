// A test video made by the browser itself (no program outside it): a canvas showing the time in large
// figures, recorded with MediaRecorder to WebM (VP8 or VP9) with an Opus tone that beeps once a second, so
// Watch's checks have a real file with a picture and a sound to open.
//   makeVideo(browser, path, seconds) -> path
import { writeFileSync } from "node:fs";

export async function makeVideo(browser, path, seconds = 12) {
  const page = await browser.newPage();
  await page.goto("about:blank");
  const b64 = await page.evaluate(async (secs) => {
    const canvas = document.createElement("canvas");
    canvas.width = 640;
    canvas.height = 360;
    const g = canvas.getContext("2d");
    const audio = new AudioContext();
    const dest = audio.createMediaStreamDestination();
    const osc = audio.createOscillator();
    const amp = audio.createGain();
    amp.gain.value = 0;
    osc.frequency.value = 880;
    osc.connect(amp).connect(dest);
    osc.start();
    for (let s = 0; s < secs; ++s) {
      amp.gain.setValueAtTime(0.5, audio.currentTime + s);
      amp.gain.setValueAtTime(0, audio.currentTime + s + 0.08);
    }
    const stream = new MediaStream([...canvas.captureStream(30).getVideoTracks(), ...dest.stream.getAudioTracks()]);
    const type = MediaRecorder.isTypeSupported("video/webm;codecs=vp9,opus") ? "video/webm;codecs=vp9,opus" : "video/webm";
    const rec = new MediaRecorder(stream, { mimeType: type });
    const parts = [];
    rec.ondataavailable = (e) => parts.push(e.data);
    const start = performance.now();
    const draw = () => {
      const t = (performance.now() - start) / 1000;
      g.fillStyle = t % 1 < 0.08 ? "#fff" : "#123";
      g.fillRect(0, 0, 640, 360);
      g.fillStyle = "#e6be7a";
      g.font = "bold 120px sans-serif";
      g.fillText(t.toFixed(1), 160, 230);
      if (t < secs) requestAnimationFrame(draw);
    };
    rec.start(250);
    draw();
    await new Promise((r) => setTimeout(r, secs * 1000));
    rec.stop();
    await new Promise((r) => (rec.onstop = r));
    const blob = new Blob(parts, { type: "video/webm" });
    const bytes = new Uint8Array(await blob.arrayBuffer());
    let s = "";
    for (let i = 0; i < bytes.length; i += 0x8000) s += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
    return btoa(s);
  }, seconds);
  await page.close();
  writeFileSync(path, Buffer.from(b64, "base64"));
  return path;
}
