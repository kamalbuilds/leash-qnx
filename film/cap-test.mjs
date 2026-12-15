import { openTab, sleep } from './cdp.mjs';
const t = await openTab('http://127.0.0.1:8090/');
try {
  await sleep(1500);
  await t.start();
  await sleep(4000);
  const r = await t.stop('/Users/kamal/Desktop/qnx-hack/leash/film/clips/cap-test.mp4');
  console.log(JSON.stringify(r));
} finally { await t.close(); }
