import {installTitleLayout} from './dom-title-layout.mjs';

const {window:api, core} = window.__TAURI__;
const win = api.getCurrentWindow();
const slot = document.querySelector('#slot'), row = slot.firstElementChild;
const [drag, group] = row.children, [min, max, close] = group.children;
const host = () => row.querySelector('window-changer-lights');
const keys = () => [...(host()?.shadowRoot.children ?? [])];
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
function check(ok, name) { if (!ok) throw Error(name); }
function lit(names) {
  check(keys().map(b => b.title).join(',') === names, 'visible roles ' + names);
  check(host().getBoundingClientRect().left === 0 && drag.clientWidth, 'leading edge and drag');
}
function empty() {
  check(!keys().length && !host()?.offsetWidth && drag.clientWidth, 'empty strip occupies space');
}

async function child() {
  min.remove();
  max.remove();
  close.onclick = () => win.close();
  close.style.opacity = "0";
  installTitleLayout(slot);
  empty();
  await win.show();
  await frame();
  check(group.inert, 'hidden child command');
  close.style.removeProperty("opacity");
  await frame();
  lit('Close');
  keys()[0].click();
}

async function main() {
  const calls = [];
  for (const b of [min,max,close]) b.onclick = () => calls.push(b.title);
  const binding = installTitleLayout(slot);
  await win.show();
  await frame();
  const originalRed = keys()[0], originalGreen = keys()[2];
  originalGreen.focus();
  close.style.opacity = '0';
  originalRed.click(); // Before mutation delivery, the command must already be retired.
  await frame();
  check(!calls.length, 'transparent close dispatched');
  lit('Minimize,Maximize');
  check(keys()[1] === originalGreen && host().shadowRoot.activeElement === originalGreen, 'opacity focus');
  close.style.opacity = '0.5';
  await frame();
  lit('Close,Minimize,Maximize');
  check(keys()[0] !== originalRed && keys()[2] === originalGreen, 'opacity re-entry');
  close.style.removeProperty('opacity');
  group.style.opacity = '0';
  await frame();
  empty();
  originalGreen.click();
  close.click();
  check(!calls.length && group.inert, 'transparent group released a command');
  group.style.removeProperty('opacity');
  await frame();
  lit('Close,Minimize,Maximize');
  const [red,yellow,green] = keys();
  green.focus();
  min.hidden = true;
  await frame();
  lit('Close,Maximize');
  check(keys()[1] === green && host().shadowRoot.activeElement === green, 'retained focus');
  yellow.click();
  min.click();
  max.click();
  check(!calls.length && group.inert, 'retired and stock commands');
  titleSkin(true);
  await frame();
  lit('Maximize');
  red.click();
  keys()[0].click();
  check(calls.join() === 'Maximize', 'wrong command after reordering');
  max.hidden = true;
  await frame();
  empty();
  check(drag.clientWidth === row.clientWidth && group.inert, 'empty grid drag track');
  max.click();
  close.click();
  min.hidden = false;
  row.dir = 'rtl';
  await frame();
  lit('Minimize');
  keys()[0].click();
  titleSkin(false);
  max.hidden = false;
  await frame();
  lit('Close,Minimize,Maximize');
  check(keys()[0] !== red && keys()[2] !== green && calls.join() === 'Maximize,Minimize','stale keys');
  binding.dispose();
  function titleSkin(hidden) {
    if (hidden) {
      const style = document.createElement('style');
      style.id = 'skin';
      style.textContent = '#titlebar-close {visibility:hidden}';
      document.head.append(style);
    } else document.querySelector('#skin').remove();
  }

  row.className = '';
  row.style.cssText = 'display:flex;box-sizing:border-box;width:100%;height:36px;padding:8px';
  drag.style.flex = 'auto';
  const help = document.createElement('button');
  help.onclick = () => calls.push('Help');
  group.insertBefore(help, max);
  const flex = installTitleLayout(slot, {resolveButtons: () =>
    ({close, minimize:min, maximizeRestore:max, tools:[help]})});
  help.focus();
  close.style.opacity = '0';
  max.hidden = true;
  await frame();
  lit('Minimize');
  check(document.activeElement === help && help.checkVisibility() && !help.inert, 'business focus');
  close.click();
  close.style.display = 'none';
  close.style.removeProperty('opacity');
  await frame();
  lit('Minimize');
  help.click();
  const stale = keys()[0];
  min.hidden = true;
  stale.click();
  empty();
  check(getComputedStyle(row).paddingLeft === '8px' && [close,min,max].every(b => b.inert), 'mixed empty');
  min.hidden = false;
  await frame();
  lit('Minimize');
  check(keys()[0] !== stale && calls.join() === 'Maximize,Minimize,Help', 'mixed stale dispatch');
  flex.dispose();
  check(!host() && !min.inert && min.checkVisibility() && !max.inert && max.hidden &&
    !close.inert && !close.checkVisibility(), 'handback preserves latest state');
  // Whole-row dragging with a group of its own. A skin can move the
  // retained green button while it is pressed without replacing any node.
  drag.remove();
  help.remove();
  row.setAttribute('data-tauri-drag-region','true');
  row.style.cssText += ';position:fixed;inset:0 0 auto;align-items:center;justify-content:flex-end;-webkit-app-region:drag';
  group.style.webkitAppRegion = 'no-drag';
  close.style.display = '';
  max.hidden = false;
  const pinned = installTitleLayout(slot, {resolveButtons: () => ({close, minimize:min, maximizeRestore:max})});
  check(keys().length === 3, 'fixed group');
  const retained = keys()[2];
  const pointer = type => retained.dispatchEvent(new PointerEvent(type,
    {bubbles:true, composed:true, pointerType:'mouse', pointerId:1, isPrimary:true, detail:1}));
  pointer('pointerdown');
  titleSkin(true);
  await frame();
  check(keys().length === 2 && keys()[1] === retained && host().getBoundingClientRect().left === 0,
    'fixed skin front');
  pointer('pointerup');
  pointer('click');
  check(calls.length === 3, 'held green moved during skin change');
  retained.click();
  check(calls.at(-1) === 'Maximize' && calls.length === 4, 'fresh green');
  min.hidden = max.hidden = true;
  await frame();
  check(!host()?.offsetWidth && group.inert && getComputedStyle(row).paddingLeft === '8px', 'fixed empty');
  titleSkin(false);
  await frame();
  check(keys().length === 1 && keys()[0].title === 'Close' && host().getBoundingClientRect().left === 0,
    'fixed close-only');
  pinned.dispose();
  let done;
  const closed = new Promise(resolve => { done = resolve; });
  await window.__TAURI__.event.once('dialog-destroyed', done);
  await core.invoke('open_dialog');
  await closed;
  check(await win.isVisible(), 'parent survival');
  return 'PASS Tauri visibility: command and group opacity, grid, mixed and fixed flex, interrupted green, RTL, focus, empty drag track, stale commands, tools, handback, owned close';
}
(win.label === 'dialog' ? child() : main().then(result => core.invoke('finish',{result})))
  .catch(error => core.invoke('finish',{result:'FAIL '+error.message+' '+error.stack}));
