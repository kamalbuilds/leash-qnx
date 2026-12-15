// CDP screencast recorder for a Brave tab (the deepsurge profile). No second browser is launched.
// import { openTab } from './cdp.mjs'; const t = await openTab(url); await t.start(); ...; await t.stop('out.mp4'); await t.close();
// Run under: lockf -t 0 /tmp/deepsurge-rec.lock node script.mjs   (one recorder at a time, tab must paint)
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import { execFileSync } from 'node:child_process';
const FF = '/opt/homebrew/opt/ffmpeg-full/bin/ffmpeg';
export const PORT = process.env.BH_PORT || 9396;
const sleep = ms => new Promise(r => setTimeout(r, ms));
export { sleep };

export async function openTab(url, { w = 1920, h = 1080 } = {}) {
  const info = await (await fetch('http://127.0.0.1:' + PORT + '/json/new?' + encodeURI(url), { method: 'PUT' })).json();
  const ws = new WebSocket(info.webSocketDebuggerUrl);
  await new Promise((res, rej) => { ws.onopen = res; ws.onerror = rej; });
  let id = 0; const pending = new Map(); const handlers = [];
  ws.onmessage = ev => {
    const m = JSON.parse(ev.data);
    if (m.id && pending.has(m.id)) { const p = pending.get(m.id); pending.delete(m.id); m.error ? p.rej(new Error(JSON.stringify(m.error))) : p.res(m.result); }
    else handlers.forEach(f => f(m));
  };
  const send = (method, params = {}) => new Promise((res, rej) => { const i = ++id; pending.set(i, { res, rej }); ws.send(JSON.stringify({ id: i, method, params })); });
  await send('Page.enable'); await send('Runtime.enable');
  await send('Page.bringToFront');
  await send('Emulation.setFocusEmulationEnabled', { enabled: true }).catch(() => {});
  await send('Emulation.setDeviceMetricsOverride', { width: w, height: h, deviceScaleFactor: 1, mobile: false });
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'cdp-'));
  let frames = [], n = 0, t0 = 0, recording = false;
  handlers.push(m => {
    if (m.method !== 'Page.screencastFrame') return;
    send('Page.screencastFrameAck', { sessionId: m.params.sessionId }).catch(() => {});
    if (!recording) return;
    const f = path.join(dir, String(n++).padStart(6, '0') + '.jpg');
    fs.writeFileSync(f, Buffer.from(m.params.data, 'base64'));
    frames.push({ f, t: m.params.metadata.timestamp });
  });
  const api = {
    send, dir,
    async eval(expr) { const r = await send('Runtime.evaluate', { expression: expr, awaitPromise: true, returnByValue: true }); if (r.exceptionDetails) throw new Error(JSON.stringify(r.exceptionDetails).slice(0, 300)); return r.result.value; },
    async goto(u) { await send('Page.navigate', { url: u }); await sleep(800); },
    async key(key, code = key, vk = 0) { await send('Input.dispatchKeyEvent', { type: 'keyDown', key, code, windowsVirtualKeyCode: vk }); await send('Input.dispatchKeyEvent', { type: 'keyUp', key, code, windowsVirtualKeyCode: vk }); },
    async enter() { await send('Input.dispatchKeyEvent', { type: 'keyDown', key: 'Enter', code: 'Enter', windowsVirtualKeyCode: 13, text: '\r' }); await send('Input.dispatchKeyEvent', { type: 'keyUp', key: 'Enter', code: 'Enter', windowsVirtualKeyCode: 13 }); },
    // real key events, one char at a time, so the page sees input like a person typing
    async type(text, perChar = 55) { for (const ch of text) { await send('Input.dispatchKeyEvent', { type: 'keyDown', key: ch, text: ch }); await send('Input.dispatchKeyEvent', { type: 'keyUp', key: ch }); await sleep(perChar + Math.random() * 30); } },
    async click(selector) { const r = await api.eval('(()=>{const e=document.querySelector(' + JSON.stringify(selector) + ');if(!e)return null;const b=e.getBoundingClientRect();return [b.x+b.width/2,b.y+b.height/2]})()'); if (!r) throw new Error('no element ' + selector); for (const type of ['mousePressed', 'mouseReleased']) await send('Input.dispatchMouseEvent', { type, x: r[0], y: r[1], button: 'left', clickCount: 1 }); },
    // polls Page.captureScreenshot (works for tabs the compositor is not painting; screencast delivered 1 frame)
    async start() {
      frames = []; n = 0; recording = true; t0 = Date.now();
      api._loop = (async () => { while (recording) { const r = await send('Page.captureScreenshot', { format: 'jpeg', quality: 90 }).catch(() => null); if (!r || !recording) continue; const f = path.join(dir, String(n++).padStart(6, '0') + '.jpg'); fs.writeFileSync(f, Buffer.from(r.data, 'base64')); frames.push({ f, t: Date.now() / 1000 }); } })();
    },
    // writes mp4 (30 fps CFR) from timestamped frames; returns {seconds, frames}
    async stop(out) {
      recording = false; await api._loop;
      if (frames.length < 2) throw new Error('only ' + frames.length + ' frames: tab not painting (bring window to front)');
      const list = path.join(dir, 'list.txt');
      const lines = frames.map((fr, i) => "file '" + fr.f + "'\nduration " + ((i + 1 < frames.length ? frames[i + 1].t - fr.t : 0.5)).toFixed(4));
      lines.push("file '" + frames[frames.length - 1].f + "'");
      fs.writeFileSync(list, lines.join('\n'));
      execFileSync(FF, ['-y', '-v', 'error', '-f', 'concat', '-safe', '0', '-i', list, '-vf', 'fps=30,scale=' + w + ':' + h + ',format=yuv420p', '-c:v', 'libx264', '-crf', '17', '-preset', 'fast', out]);
      return { seconds: frames[frames.length - 1].t - frames[0].t, frames: frames.length };
    },
    async close() { try { ws.close(); } catch {} await fetch('http://127.0.0.1:' + PORT + '/json/close/' + info.id).catch(() => {}); },
  };
  return api;
}
