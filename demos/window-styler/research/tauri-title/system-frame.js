import {installTitleLayout} from './dom-title-layout.mjs';

const {window:api,core} = window.__TAURI__;
const win = api.getCurrentWindow();
const slot = document.querySelector('#slot');
const title = slot.firstElementChild;
const group = title.querySelector('.controls');
const input = document.querySelector('input');
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
const snapshot = stage => core.invoke('frame_snapshot', {stage});
const workspace = action => core.invoke('workspace', {action});
let business = [];
const full = [0xefa0,0xefa1,0xefa2,0xefa3];
const check = (ok, label) => { if (!ok) throw Error(label); };
async function state(stage, expected) {
  await frame();
  const ids = await snapshot(stage);
  check(ids.join() === [...expected, ...business].join() && input.value === 'edited', stage + ': ' + ids);
}
function verifyNative() {
  check(!slot.checkVisibility() && !slot.querySelector('window-changer-lights') &&
    !group.checkVisibility(), 'native and DOM titles overlapped');
}
function verifyCustom() {
  const lights = slot.querySelector('window-changer-lights');
  check(lights?.getBoundingClientRect().left === 0 && group.inert && !group.checkVisibility() &&
    lights.shadowRoot.children.length === group.children.length, 'DOM handoff ' + JSON.stringify({width:innerWidth, height:innerHeight,
      slot:slot.checkVisibility(), bar:lights?.getBoundingClientRect().left,
      inert:group.inert, keys:lights?.shadowRoot.children.length, originals:group.children.length}));
  return lights.shadowRoot.firstElementChild;
}
const renderer = {
  render(write) { return write(); },
  refresh(write) { return this.render(write); }
};
function resolveButtons() {
  return {close:group.querySelector('#titlebar-close'),
    minimize:group.querySelector('#titlebar-minimize'),
    maximizeRestore:group.querySelector('#titlebar-maximize')};
}
async function test() {
  input.value = 'edited';
  let helped = 0;
  const help = document.querySelector('#help');
  help.onclick = () => ++helped;
  if (win.label === 'dialog') group.replaceChildren(resolveButtons().close);
  let closeCalls = 0;
  resolveButtons().close.onclick = () => ++closeCalls;
  const original = win.setDecorations;
  let rejectNext = false;
  // Simulate a denied decoration IPC without changing the native window.
  const decorate = win.setDecorations = function(value) {
    if (rejectNext) {
      rejectNext = false;
      return Promise.reject(new Error('fixture rejection'));
    }
    return original.call(this, value);
  };
  const binding = installTitleLayout(slot, {renderer, win, resolveButtons});
  if (win.label === 'dialog') {
    const stale = verifyCustom();
    await snapshot('child hidden');
    await win.show();
    await state('child custom', []);
    rejectNext = true;
    await win.setDecorations(true).then(() => check(false, 'missing rejection'),
      error => check(error.message === 'fixture rejection', 'rejection mismatch'));
    verifyCustom();
    await win.setDecorations(true);
    verifyNative();
    stale.click();
    resolveButtons().close.click();
    check(closeCalls === 0, 'hidden DOM close');
    await state('child system', [0xefa0,0xefa3]);
    await win.setDecorations(false);
    await frame();
    verifyCustom().click();
    check(closeCalls === 1, 'owned active close');
    await state('child returned custom', []);
    await win.setDecorations(true);
    verifyNative();
    await state('child returned native', [0xefa0,0xefa3]);
    let onVeto;
    const veto = new Promise(resolve => { onVeto = resolve; });
    const unlisten = await win.onCloseRequested(event => { event.preventDefault(); onVeto(); });
    await core.invoke('select_red');
    await veto;
    await snapshot('keyboard veto');
    await unlisten();
    help.click();
    check(helped === 1 && await win.isVisible(), 'help after close veto');
    await state('PASS owned', [0xefa0,0xefa3]);
    return;
  }
  await workspace('add');
  business = await snapshot('main hidden');
  check(business.length === 1 && business[0] > 0 && business[0] < 0xefa0, 'original menu');
  const first = win.setDecorations(true);
  verifyNative();
  await Promise.all([first, win.show()]);
  renderer.refresh(() => { title.dir = 'rtl'; });
  verifyNative();
  await state('initial system', full);
  await win.toggleMaximize();
  check(await win.isMaximized(), 'maximize');
  await state('maximized', full);
  await win.toggleMaximize();
  await win.setMaximizable(false);
  await state('remove maximize', [0xefa0,0xefa1,0xefa3]);
  await win.setMaximizable(true);
  await win.setMinimizable(false);
  await state('remove minimize', [0xefa0,0xefa2,0xefa3]);
  await win.setMinimizable(true);
  await win.setFullscreen(true);
  verifyNative();
  await state('fullscreen', []);
  await win.setFullscreen(false);
  await state('restored', full);
  // A minimized WebView can suspend animation frames. Switch the
  // native decoration there and inspect the first frame on return.
  await win.minimize();
  check(await win.isMinimized(), 'minimized before custom');
  await win.setDecorations(false);
  renderer.refresh(() => { title.dir = 'ltr'; });
  await snapshot('iconic custom');
  await win.unminimize();
  await frame();
  verifyCustom();
  const ids = await snapshot('custom');
  check(ids.join() === business.join() && input.value === 'edited', 'custom: ' + ids);
  await win.minimize();
  check(await win.isMinimized(), 'minimized before system');
  await win.setDecorations(true);
  verifyNative();
  await snapshot('iconic system');
  await win.unminimize();
  await state('system again', full);
  let invoked = 0;
  let signal;
  const clicked = new Promise(resolve => { signal = resolve; });
  const unlisten = await win.listen('inspect-invoked', () => { ++invoked; signal(); });
  await workspace('select');
  await clicked;
  await state('original menu invoked', full);
  check(invoked === 1, 'business action count');
  unlisten();
  await workspace('remove');
  business = [];
  await state('single view', full);
  await Promise.all([win.setDecorations(false), win.setDecorations(true), win.setDecorations(false)]);
  await state('queued custom', []);
  verifyCustom();
  await win.setFullscreen(true);
  verifyNative();
  await state('custom fullscreen', []);
  await win.setFullscreen(false);
  await state('custom restored', []);
  verifyCustom();
  await win.setDecorations(true);
  await state('queued native', full);
  verifyNative();
  // Host takes over the slot on unmount. No intercepted method remains.
  title.style.display = 'none';
  binding.dispose();
  check(win.setDecorations === decorate && !group.inert && slot.checkVisibility(), 'release');
  win.setDecorations = original;
  await core.invoke('open_dialog');
  help.click();
  check(helped === 1, 'help after decoration changes');
  await state('PASS main', full);
}
test().catch(error => snapshot('FAIL ' + error.message));
