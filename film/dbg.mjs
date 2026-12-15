import { openTab, sleep } from './cdp.mjs';
const t = await openTab('http://127.0.0.1:8091/');
try {
  await sleep(2500);
  console.log('hasFocus', await t.eval('document.hasFocus()'), 'vis', await t.eval('document.visibilityState'));
  await t.start(); await sleep(1000);
  console.log('hasFocus rec', await t.eval('document.hasFocus()'), 'vis', await t.eval('document.visibilityState'));
  await t.eval("document.getElementById('say').focus()");
  console.log('active', await t.eval('document.activeElement.id'));
  await t.type('abc', 60); await sleep(300);
  console.log('typed keyEvent:', await t.eval("document.getElementById('say').value"));
  await t.send('Input.insertText', { text: 'xyz' }); await sleep(300);
  console.log('typed insertText:', await t.eval("document.getElementById('say').value"));
  await t.stop('/tmp/dbg.mp4');
} finally { await t.close(); }
