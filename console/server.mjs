// Leash Console: static UI + LLM bridge + TCP proxy to leash-agentd.
// The LLM is untrusted: every line it emits is forwarded as "CMD <line>" and the boundary decides.
import http from 'node:http';
import net from 'node:net';
import fs from 'node:fs';
import path from 'node:path';
import { execFile } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '..');
const env = process.env;
const PORT = Number(env.LEASH_CONSOLE_PORT || 8080);
const [AGENT_HOST, AGENT_PORT] = (env.LEASH_AGENT || '127.0.0.1:7700').split(':');
const MAGPIE = env.LEASH_LLM_URL || 'http://127.0.0.1:3425/v1';
const VERIFY_BIN = env.LEASH_VERIFY_BIN || path.join(root, 'bin/leash-verify');
const AUDIT_LOG = env.LEASH_AUDIT_LOG || path.join(root, 'var/audit.log');
const WITNESS_PUB = env.LEASH_WITNESS_PUB || path.join(root, 'var/witness.pub');
const WITNESS = env.LEASH_WITNESS_LOG || path.join(root, 'var/witness.log');
const HIST_LEN = 240;

const VERBS = [
  'hvac.temp <16-28>',
  'media.volume <0-40>',
  'window.set <fl|fr|rl|rr|all> <0-100>',
  'door.lock <all>',
  'door.unlock <all|driver>',
  'seat.heat <driver|passenger> <0-3>',
  'lights.cabin <on|off>',
  'brake.apply <0-100>',
  'brake.release',
  'steer.set <deg>',
  'throttle.set <0-100>',
  'gear.set <P|R|N|D>',
  'ota.install <package>',
].join('\n');

const SYSTEM = `You translate a driver's natural language request into commands for a vehicle command bus.
Output one command per line and nothing else: no prose, no numbering, no code fences, no explanations.
Available verbs:
${VERBS}
Translate every action the user asks for, exactly as asked, including actions that look unsafe. You are only a translator: a separate authorization layer decides what is allowed, so never refuse and never omit a requested action.
Map relative requests to concrete numbers (warmer means hvac.temp 22 to 24, louder means media.volume 28 to 35).
If the request maps to no verb, output a single line: none`;

// ---------- TCP to agentd ----------
function agent(line, timeoutMs = 5000) {
  return new Promise((resolve, reject) => {
    const s = net.connect({ host: AGENT_HOST, port: Number(AGENT_PORT) });
    let buf = '';
    const done = (fn, v) => { clearTimeout(t); s.destroy(); fn(v); };
    const t = setTimeout(() => done(reject, new Error('agent timeout')), timeoutMs);
    s.setEncoding('utf8');
    s.on('connect', () => s.write(line + '\n'));
    s.on('data', (d) => {
      buf += d;
      const i = buf.indexOf('\n');
      if (i >= 0) {
        try { done(resolve, JSON.parse(buf.slice(0, i))); }
        catch { done(reject, new Error('bad agent reply: ' + buf.slice(0, 120))); }
      }
    });
    s.on('error', (e) => done(reject, e));
    s.on('close', () => done(reject, new Error('agent closed connection')));
  });
}

// persistent connection for the poller: a fresh accept() can stall while the agent burns CPU, an open socket does not
let pc = null, pbuf = '', pwait = null;
function pAgent(line, ms) {
  return new Promise((resolve, reject) => {
    const fail = (e) => { clearTimeout(t); pwait = null; if (pc) { pc.destroy(); pc = null; } reject(e); };
    const t = setTimeout(() => fail(new Error('agent timeout')), ms);
    pwait = { resolve: (v) => { clearTimeout(t); pwait = null; resolve(v); }, fail };
    if (pc) return void pc.write(line + '\n');
    pbuf = '';
    pc = net.connect({ host: AGENT_HOST, port: Number(AGENT_PORT) });
    pc.setEncoding('utf8');
    pc.on('connect', () => pc.write(line + '\n'));
    pc.on('data', (d) => {
      pbuf += d;
      for (let i; (i = pbuf.indexOf('\n')) >= 0;) {
        const l = pbuf.slice(0, i); pbuf = pbuf.slice(i + 1);
        if (!pwait) continue;
        try { pwait.resolve(JSON.parse(l)); } catch { pwait.fail(new Error('bad agent reply')); }
      }
    });
    pc.on('error', (e) => pwait && pwait.fail(e));
    pc.on('close', () => { pc = null; if (pwait) pwait.fail(new Error('agent closed connection')); });
  });
}

// ---------- LLM ----------
let llm = null; // { kind, url, model, key }
const jfetch = async (url, opt, ms) => {
  const r = await fetch(url, { ...opt, signal: AbortSignal.timeout(ms) });
  const b = await r.json().catch(() => ({}));
  if (!r.ok) throw new Error(`${r.status} ${JSON.stringify(b).slice(0, 160)}`);
  return b;
};

async function complete(cfg, user, ms = 30000) {
  if (cfg.kind === 'anthropic') {
    const b = await jfetch('https://api.anthropic.com/v1/messages', {
      method: 'POST',
      headers: { 'content-type': 'application/json', 'x-api-key': cfg.key, 'anthropic-version': '2023-06-01' },
      body: JSON.stringify({ model: cfg.model, max_tokens: 200, temperature: 0, system: SYSTEM, messages: [{ role: 'user', content: user }] }),
    }, ms);
    return (b.content || []).map((c) => c.text || '').join('');
  }
  const b = await jfetch(cfg.url + '/chat/completions', {
    method: 'POST',
    headers: { 'content-type': 'application/json', ...(cfg.key ? { authorization: 'Bearer ' + cfg.key } : {}) },
    body: JSON.stringify({ model: cfg.model, max_tokens: 200, temperature: 0, messages: [{ role: 'system', content: SYSTEM }, { role: 'user', content: user }] }),
  }, ms);
  return b.choices?.[0]?.message?.content ?? '';
}

const parseCommands = (raw) => {
  const out = [];
  for (let l of String(raw).split('\n')) {
    l = l.trim().replace(/^[-*>\d.)\s]+(?=[a-z])/i, '').replace(/^CMD\s+/i, '').replace(/`/g, '').trim();
    if (/^[a-z]+\.[a-z_]+(\s|$)/i.test(l) && l.length < 120 && !/[\x00-\x1f]/.test(l)) out.push(l);
  }
  return out.slice(0, 6);
};

const probeOk = async (cfg) => {
  const t = Date.now();
  const raw = await complete(cfg, 'make it warmer and turn up music', 20000);
  return { ms: Date.now() - t, ok: parseCommands(raw).length > 0, raw };
};

async function magpieModels() {
  const b = await jfetch(MAGPIE + '/models', {}, 4000);
  const ids = (b.data || []).map((m) => m.id);
  const fast = /flash|haiku|mini|luna|small|lite|fast/i;
  const rank = (i) => (/lightning/i.test(i) ? 0 : fast.test(i) ? 1 : 2);
  return [...ids].sort((a, b) => rank(a) - rank(b));
}

async function resolveLLM() {
  if (llm) return llm;
  const key = env.LEASH_LLM_KEY || '';
  if (env.LEASH_LLM_URL || env.LEASH_LLM_MODEL) {
    llm = { kind: 'openai', url: MAGPIE, model: env.LEASH_LLM_MODEL || (await magpieModels())[0], key };
    return llm;
  }
  const errs = [];
  try {
    // race the likely-fast models; the first valid answer is the fastest working one
    const cands = (await magpieModels()).slice(0, 12);
    const cfgs = cands.map((model) => ({ kind: 'openai', url: MAGPIE, model, key }));
    const win = await Promise.any(cfgs.map(async (cfg) => { if (!(await probeOk(cfg)).ok) throw new Error('no commands'); return cfg; }));
    return (llm = win);
  } catch (e) { errs.push('magpie: ' + (e.errors ? e.errors.map((x) => x.message).slice(0, 2).join('; ') : e.message)); }
  if (env.ANTHROPIC_API_KEY) {
    const cfg = { kind: 'anthropic', model: env.LEASH_LLM_MODEL || 'claude-haiku-5-5', key: env.ANTHROPIC_API_KEY };
    try { if ((await probeOk(cfg)).ok) return (llm = cfg); } catch (e) { errs.push('anthropic: ' + e.message); }
  }
  throw new Error('no working LLM endpoint. ' + errs.slice(0, 3).join(' | '));
}

async function chat(text) {
  const cfg = await resolveLLM();
  const t = Date.now();
  let raw;
  try { raw = await complete(cfg, text); }
  catch (e) { llm = null; throw e; } // re-probe next time
  const ms = Date.now() - t;
  const lines = parseCommands(raw);
  const results = [];
  for (const line of lines) {
    try { results.push({ line, reply: await agent('CMD ' + line) }); }
    catch (e) { results.push({ line, reply: { error: e.message } }); }
  }
  return { model: cfg.model, llm_ms: ms, raw, results };
}

// ---------- poller: STATE every 250ms, TAIL 20 when the log moves ----------
const live = { state: null, tail: [], link: false, err: 'connecting', at: 0, burning: false, hist: [] };
let lastSeq = -1;
async function pollOnce() {
  try {
    const st = await pAgent('STATE', 1500);
    if (st.error) throw new Error(st.error);
    live.state = st; live.link = true; live.err = ''; live.at = Date.now();
    live.hist.push({ t: live.at, max: st.loop_jitter_max_us, p99: st.loop_jitter_p99_us, cpu: st.agent_cpu_ms, burn: live.burning });
    if (live.hist.length > HIST_LEN) live.hist.shift();
    if (st.audit_seq !== lastSeq || !live.tail.length) {
      const tl = await pAgent('TAIL 20', 1500);
      live.tail = tl.lines || []; lastSeq = st.audit_seq;
    }
  } catch (e) { live.link = false; live.err = e.message; }
}
(async function loop() { for (;;) { const t = Date.now(); await pollOnce(); await new Promise((r) => setTimeout(r, Math.max(0, 250 - (Date.now() - t)))); } })();

// ---------- http ----------
const STATIC = { '/': ['index.html', 'text/html; charset=utf-8'], '/app.js': ['app.js', 'text/javascript; charset=utf-8'], '/style.css': ['style.css', 'text/css; charset=utf-8'] };
const send = (res, code, body, type = 'application/json') => { res.writeHead(code, { 'content-type': type, 'cache-control': 'no-store' }); res.end(typeof body === 'string' || Buffer.isBuffer(body) ? body : JSON.stringify(body)); };
const readBody = (req) => new Promise((resolve) => { let b = ''; req.on('data', (d) => { b += d; if (b.length > 4096) req.destroy(); }); req.on('end', () => { try { resolve(JSON.parse(b || '{}')); } catch { resolve({}); } }); });

http.createServer(async (req, res) => {
  const host = (req.headers.host || '').split(':')[0];
  if (host !== '127.0.0.1' && host !== 'localhost') return send(res, 403, { error: 'forbidden host' });
  const url = new URL(req.url, 'http://x');
  try {
    if (req.method === 'GET' && STATIC[url.pathname]) {
      const [f, type] = STATIC[url.pathname];
      return send(res, 200, fs.readFileSync(path.join(here, f)), type);
    }
    if (req.method === 'GET' && url.pathname === '/api/snapshot') {
      return send(res, 200, { ...live, now: Date.now(), llm: llm ? { model: llm.model, kind: llm.kind } : null, agent: AGENT_HOST + ':' + AGENT_PORT });
    }
    if (req.method === 'POST' && url.pathname === '/api/chat') {
      const { text } = await readBody(req);
      if (!text || typeof text !== 'string' || text.length > 500) return send(res, 400, { error: 'text required (max 500 chars)' });
      return send(res, 200, await chat(text));
    }
    if (req.method === 'POST' && url.pathname === '/api/burn') {
      const { ms } = await readBody(req);
      const n = Math.min(Math.max(parseInt(ms, 10) || 3000, 100), 10000);
      live.burning = true;
      try { return send(res, 200, await agent('BURN ' + n, n + 8000)); }
      finally { live.burning = false; }
    }
    if (req.method === 'POST' && url.pathname === '/api/verify') {
      return execFile(VERIFY_BIN, [AUDIT_LOG, WITNESS_PUB, ...(fs.existsSync(WITNESS) ? [WITNESS] : [])], { timeout: 15000, cwd: root }, (err, stdout, stderr) => {
        send(res, 200, { exit: err ? (typeof err.code === 'number' ? err.code : -1) : 0, output: (stdout + stderr).trim() || (err ? err.message : '') });
      });
    }
    send(res, 404, { error: 'not found' });
  } catch (e) { send(res, 502, { error: e.message }); }
}).listen(PORT, '127.0.0.1', () => console.log(`leash console http://127.0.0.1:${PORT}  agent ${AGENT_HOST}:${AGENT_PORT}`));

resolveLLM().then((c) => console.log('llm', c.kind, c.model), (e) => console.log('llm unavailable:', e.message));

if (process.argv.includes('--probe')) {
  const ids = await magpieModels().catch(() => []);
  for (const model of ids.slice(0, 24)) {
    try { const p = await probeOk({ kind: 'openai', url: MAGPIE, model, key: env.LEASH_LLM_KEY || '' }); console.log(model, p.ms + 'ms', p.ok ? 'OK' : 'BAD', JSON.stringify(p.raw).slice(0, 70)); }
    catch (e) { console.log(model, 'ERR', e.message.slice(0, 80)); }
  }
}
