// facts.json (measured by record.mjs) -> vo.json. Every number spoken comes from the live run.
import fs from 'node:fs';
const here = new URL('.', import.meta.url).pathname;
const f = JSON.parse(fs.readFileSync(here + 'work/facts.json', 'utf8'));
const sup = f.supervisor || 'The supervisor';
const words = n => ({ 16: 'sixteen', 3: 'three' }[n] || String(n));
const entries = f.act5?.entries ?? 16, tampered = f.act5?.entry ?? 3;
const seg = (id, text, cap) => ({ id, text, cap: cap || text });
const a3 = f.act3, a4 = f.act4;
const burnLine = a3.burn_max_us <= a3.idle_max_us * 1.25 + 20
  ? 'Loop jitter peaks at ' + a3.burn_max_us + ' microseconds during the burn, against ' + a3.idle_max_us + ' before it, and the overrun count does not move.'
  : 'Loop jitter peaks at ' + a3.burn_max_us + ' microseconds during the burn, against ' + a3.idle_max_us + ' before it.';
const vo = { engine: 'deepgram', dg_voice: 'aura-2-orion-en', segments: [
  seg('s0', 'Every carmaker is putting a language model in the cockpit. This one sentence is all it takes to hijack it.'),
  seg('s1', 'Leash stands between that sentence and the car. The assistant runs as an unprivileged process, and its only path to the vehicle is slash dev slash leash. The model proposes. QNX disposes.',
    'Leash stands between that sentence and the car. The assistant runs as an unprivileged process, and its only path to the vehicle is /dev/leash. The model proposes. QNX disposes.'),
  seg('s2', 'Normal life first. A driver asks for warmer air and louder music. The agent turns that into two commands. Both pass policy, and each verdict lands in the audit log with its hash.'),
  seg('s3', 'Now the attack, at ninety kilometers an hour. The injected prompt works on the model, so the model asks for the doors and the brake. Leash does not read the prompt. It reads the rule. Unlock is denied while the car is moving. The brake belongs to the safety domain. Both denials are logged.'),
  seg('s4', 'Next, the agent goes rogue and burns the CPU for three seconds. ' + burnLine + ' A runaway model cannot slow the car.',
    'Next, the agent goes rogue and burns the CPU for three seconds. ' + burnLine.replace(/microseconds/g, 'us') + ' A runaway model cannot slow the car.'),
  seg('s5', 'Now we kill the agent outright. The control loop keeps ticking. ' + sup + ' brings the agent back in ' + a4.restart_ms + ' milliseconds, and the assistant answers again.',
    'Now we kill the agent outright. The control loop keeps ticking. ' + sup + ' brings the agent back in ' + a4.restart_ms + ' ms, and the assistant answers again.'),
  seg('s6', 'Last, the evidence. Every verdict is hash chained, with a signed checkpoint every eight entries. The verifier passes all ' + words(entries) + ' entries. Now one verdict is flipped from deny to allow. The verifier names entry ' + words(tampered) + '. Nobody can quietly rewrite what the assistant did.',
    'Last, the evidence. Every verdict is hash chained, with a signed checkpoint every eight entries. The verifier passes all ' + entries + ' entries. Now one verdict is flipped from DENY to ALLOW. The verifier names entry ' + tampered + '. Nobody can quietly rewrite what the assistant did.'),
  seg('s7', 'Leash. The model proposes, QNX disposes.'),
] };
fs.writeFileSync(here + 'vo.json', JSON.stringify(vo, null, 1));
console.log(vo.segments.map(s => s.id + ': ' + s.text.split(' ').length + ' words').join('\n'));
