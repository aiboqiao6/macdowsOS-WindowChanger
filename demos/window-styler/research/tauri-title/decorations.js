import {installTitleLayout} from './dom-title-layout.mjs';

const {window:api, core} = window.__TAURI__;
const win = api.getCurrentWindow();
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
const check = (ok, name) => { if (!ok) throw Error(name); };

async function test() {
  const slot = document.querySelector('#slot');
  const row = document.createElement('header');
  row.setAttribute('data-tauri-drag-region', 'true');
  row.style.cssText = 'display:flex;width:100%;height:36px;position:fixed;inset:0 0 auto;' +
    'align-items:center;justify-content:flex-end;-webkit-app-region:drag';
  const group = document.createElement('div');
  group.style.cssText = 'display:flex;-webkit-app-region:no-drag';
  const calls = [];
  const controls = {};
  for (const role of ['minimize', 'maximizeRestore', 'close']) {
    const b = controls[role] = document.createElement('button');
    b.title = role;
    b.onclick = () => calls.push(role);
    group.append(b);
  }
  row.append(group);
  slot.replaceChildren(row);
  let refs = controls;
  const binding = installTitleLayout(slot, {resolveButtons: current => current === row ? refs : null});
  const lights = () => row.querySelector('window-changer-lights');
  const ready = () => lights()?.getBoundingClientRect().left === 0 && group.inert && !group.checkVisibility();
  check(ready() && !await win.isDecorated(), 'initial custom frame');
  await win.show();
  await frame();
  const first = lights().shadowRoot.firstElementChild;
  // A reactive view can publish new references before patching its DOM.
  refs = {...controls, close:controls.minimize, minimize:controls.close};
  first.click();
  check(!calls.length, 'old close invoked after reference reassignment: ' + calls);
  binding.refresh();
  const changed = lights().shadowRoot.firstElementChild;
  check(changed !== first && ready(), 'replace stale keys');
  refs = null;
  changed.click();
  check(!calls.length, 'revoked close invoked');
  binding.refresh();
  check(!lights() && !group.inert, 'release before native decorations');
  row.hidden = true;
  row.style.display = 'none';
  await win.setDecorations(true);
  await frame();
  check(await win.isDecorated() && !lights() && !group.checkVisibility(), 'native frame only');
  await win.setDecorations(false);
  refs = controls;
  row.hidden = false;
  row.style.display = 'flex';
  row.dir = 'rtl';
  await frame();
  check(!await win.isDecorated() && ready(), 'first custom frame after native');
  first.click();
  changed.click();
  lights().shadowRoot.firstElementChild.click();
  check(calls.join() === 'close', 'exactly one current close');
  binding.dispose();
  check(!lights() && !group.inert && group.checkVisibility(), 'release current title');
  return 'PASS Tauri native decorations on/off, same DOM reference change, revoked command, mirrored left=0, only current close and release';
}
test().then(result => core.invoke('finish',{result})).catch(error =>
  core.invoke('finish',{result:'FAIL '+error.message+' '+error.stack}));
