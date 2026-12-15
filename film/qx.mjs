// usage: node qx.mjs "<cmd>" : runs cmd in the QNX root shell over the serial console (ssh newmini-ts nc 127.0.0.1 5560), prints only its output
import { spawn } from 'node:child_process';
const cmd = process.argv[2]; const mark = '__QX' + (Date.now() % 100000) + '__';
const p = spawn('ssh', ['newmini-ts', 'nc 127.0.0.1 5560'], { stdio: ['pipe', 'pipe', 'ignore'] });
let buf = '';
const lines = () => buf.replace(/\r/g, '').split('\n');
const fin = () => { const L = lines(); const a = L.indexOf(mark); const b = a >= 0 ? L.indexOf(mark, a + 1) : -1; if (a < 0 || b < 0) return false; const body = L.slice(a + 1, b).filter(l => !(l.startsWith('# ') && (cmd.startsWith(l.slice(2).trim().slice(0, 30)) || l.includes('echo ' + mark)))).map(l => l.replace(/ +$/, '')); process.stdout.write(body.join('\n').replace(/\n+$/, '') + '\n'); p.kill(); process.exit(0); };
p.stdout.on('data', d => { buf += d; fin(); });
p.stdin.write('\n');
setTimeout(() => p.stdin.write('echo ' + mark + '\n' + cmd + '\necho ' + mark + '\n'), 300);
setTimeout(() => { console.error('qx timeout'); p.kill(); process.exit(2); }, +(process.env.QX_MS || 20000));
