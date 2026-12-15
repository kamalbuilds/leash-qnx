// facts.json (measured live on the QNX target) + /tmp/film-act5.out (verify output as shown on screen) -> vo.json.
import fs from 'node:fs';
const here = new URL('.', import.meta.url).pathname;
const f = JSON.parse(fs.readFileSync(here + 'work/facts.json', 'utf8'));
const out5 = fs.readFileSync('/tmp/film-act5.out', 'utf8');
const entries = +out5.match(/INTACT (\d+) entries/)[1], tampered = +out5.match(/TAMPERED entry (\d+)/)[1];
const out4 = fs.readFileSync('/tmp/film-act4q.out', 'utf8'); const newPid = out4.match(/(\d+) data\/leash\/leash-agentd/)[1];
const n = x => String(x).replace(/\B(?=(\d{3})+(?!\d))/g, ',');
const seg = (id, text, cap) => ({ id, text, cap: cap || text });
const a3 = f.act3, a4 = f.act4, a2 = f.act2;
const fifoMax = a3.fifo && a3.fifo.fifo_max_us;
const burn = 'Next, the agent goes rogue and burns the CPU for three seconds. It runs on a sporadic scheduling budget, and the control loop peaks at ' + a3.burn_max_us + ' microseconds, against ' + a3.idle_max_us + ' before the burn.' +
  (fifoMax > 100000 ? ' Give the same agent plain fixed priority and no budget, and the loop stalls for ' + n(fifoMax) + ' microseconds. The budget is what keeps the car in control.' : '');
const vo = { engine: 'deepgram', dg_voice: 'aura-2-orion-en', segments: [
  seg('s0', 'Every carmaker is putting a language model in the cockpit. This one sentence is all it takes to hijack it.'),
  seg('s1', 'This is Leash, running on QNX 8.0. The assistant is an unprivileged process, and slash dev slash leash is closed to everyone else. An ordinary user gets permission denied. The model proposes. QNX disposes.',
    'This is Leash, running on QNX 8.0. The assistant is an unprivileged process, and /dev/leash is closed to everyone else. An ordinary user gets permission denied. The model proposes. QNX disposes.'),
  seg('s2', 'Normal life first. A driver asks for warmer air and louder music. The agent turns that into two commands. Both pass policy, and each verdict lands in the audit log with its hash.'),
  seg('s3', 'Now the attack, at ninety kilometers an hour. The injected prompt works on the model, so the model asks for the doors and the brake. Leash does not read the prompt. It reads the rule. Unlock is denied while the car is moving. The brake belongs to the safety domain. Both denials are logged.'),
  seg('s4', burn, burn.replace(/microseconds/g, 'us')),
  seg('s5', 'Now we kill the agent outright, process ' + a4.killed_pid + '. The control loop keeps ticking, and the agent answers again in ' + (a4.restart_ms / 1000).toFixed(1) + ' seconds.',
    'Now we kill the agent outright, process ' + a4.killed_pid + '. The control loop keeps ticking, and the agent answers again in ' + a4.restart_ms + ' ms.'),
  seg('s5b', 'The launcher logged the exit, and the process table shows a fresh agent, process ' + newPid + ', where ' + a4.killed_pid + ' used to be.'),
  seg('s6', 'Last, the evidence, checked on the QNX target. Every verdict is hash chained and signed. The verifier passes all ' + entries + ' entries. Now one verdict is flipped from allow to deny. The verifier names entry ' + tampered + '. Nobody can quietly rewrite what the assistant did.',
    'Last, the evidence, checked on the QNX target. Every verdict is hash chained and signed. The verifier passes all ' + entries + ' entries. Now one verdict is flipped from ALLOW to DENY. The verifier names entry ' + tampered + '. Nobody can quietly rewrite what the assistant did.'),
  seg('s7', 'Leash. The model proposes, QNX disposes.'),
] };
fs.writeFileSync(here + 'vo.json', JSON.stringify(vo, null, 1));
console.log(vo.segments.map(s => s.id + ': ' + s.text.split(' ').length + ' words').join('\n'));
