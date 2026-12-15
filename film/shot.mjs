import { openTab, sleep } from './cdp.mjs';
import fs from 'node:fs';
const [url, out, wait = '2500'] = process.argv.slice(2);
const t = await openTab(url);
try { await sleep(+wait); const r = await t.send('Page.captureScreenshot', { format: 'png' }); fs.writeFileSync(out, Buffer.from(r.data, 'base64')); } finally { await t.close(); }
