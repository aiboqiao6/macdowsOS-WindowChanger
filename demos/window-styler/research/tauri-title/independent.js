import {createTauriTitleWindow, installTitleLayout} from './dom-title-layout.mjs';

const {window:api, core, event} = window.__TAURI__;
const win = api.getCurrentWindow(), child = win.label === 'dialog';
const slot = document.querySelector('#slot'), editor = document.querySelector('main input');
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
const host = () => slot.querySelector('window-changer-lights');
const keys = () => [...(host()?.shadowRoot.children ?? [])];
const check = (ok, detail) => { if (!ok) throw Error(detail); };
let row, drag, group, refs, command, helps = 0, resolves = 0, calls = 0;
const renderer = {
  render(write) { return write(); },
  refresh(write) { return this.render(write); }
};

function build(grid, mixed, first = false) {
  row = document.createElement('header');
  row.style.cssText = 'box-sizing:border-box;width:100%;height:36px;display:flex;' +
    'justify-content:flex-end;padding:10px;background:#eee';
  if (grid) row.style.cssText += ';display:grid;position:fixed;inset:0 0 auto;' +
    'grid-template-columns:minmax(0,1fr) max-content;justify-content:center;padding-block:0';
  drag = document.createElement('div');
  drag.textContent = 'Window';
  drag.style.flex = 'auto';
  drag.setAttribute('data-tauri-drag-region', '');
  group = document.createElement('div');
  group.style.display = first ? 'grid' : 'flex';
  group.style.gridAutoFlow = 'column';
  const button = (title, action) => {
    const b = document.createElement('button');
    b.title = b.textContent = title;
    b.onclick = () => { ++calls; command = action(); };
    group.append(b);
    return b;
  };
  refs = {};
  if (!child) refs.minimize = button('min', () => win.minimize());
  if (mixed) refs.tools = [button('help', () => ++helps)];
  refs.close = button('close', () => win.close());
  if (!child) refs.maximizeRestore = button('max', () => win.toggleMaximize());
  row.append(...(first ? [group, drag] : [drag, group]));
  slot.replaceChildren(row);
  return row;
}

function verify(stage, roles = child ? 'close' : 'close,min,max') {
  const bar = host(), list = keys();
  check(bar && slot.querySelectorAll('window-changer-lights').length === 1 &&
    list.map(k => k.title).join() === roles, stage + ' roles ' + list.map(k => k.title));
  check(!refs.close.checkVisibility() && (refs.tools ? refs.close.inert : group.inert),
    stage + ' originals');
  check(drag.clientWidth && drag.clientHeight && row.scrollWidth <= row.clientWidth &&
    bar.getBoundingClientRect().left === 0, stage + ' drag or left edge ' + [drag.clientWidth, drag.clientHeight, row.scrollWidth, row.clientWidth, innerHeight, bar.getBoundingClientRect().left]);
  if (refs.tools) {
    const tool = refs.tools[0];
    check(tool.checkVisibility() && !tool.inert && !group.inert &&
      tool.getBoundingClientRect().left >= bar.getBoundingClientRect().right, stage + ' tool');
  }
  const colors = {close:'rgb(255, 95, 87)', min:'rgb(255, 189, 46)', max:'rgb(40, 200, 64)'};
  list.forEach((key, i) => {
    const dot = getComputedStyle(key,'::before');
    check(dot.width === '12px' && dot.height === '12px' && dot.borderRadius === '50%' &&
      dot.backgroundColor === colors[key.title] && key.offsetWidth === 20 &&
      (!i || key.getBoundingClientRect().left - list[i-1].getBoundingClientRect().left === 20),
      stage + ' lamp ' + i);
  });
}

async function run() {
  class Factory { constructor(label, opts) { this.label = label; this.options = opts; } }
  const opts = {parent:win, visible:true, decorations:true, width:380};
  const made = createTauriTitleWindow(Factory, 'owned', opts);
  check(!made.options.visible && !made.options.decorations && made.options.parent === win &&
    made.options.width === 380 && opts.visible && opts.decorations, 'creation options');
  const prior = [renderer.render, renderer.refresh, win.show];
  slot.replaceChildren();
  const binding = installTitleLayout(slot, {win, renderer, resolveButtons:r => {
    ++resolves;
    return r === row ? refs : null;
  }});
  let blocked = false;
  try { await win.show(); } catch { blocked = true; }
  check(blocked && !(await win.isVisible()), 'early show');
  check(renderer.render(() => build(child, !child)) === row, 'return value');
  verify('pre-show');
  await win.show();
  await frame();
  verify('first frame');
  const old = host(), stale = keys()[0];
  editor.focus();
  editor.setSelectionRange(1,3);
  renderer.refresh(() => {
    row.dir = 'rtl';
    row.style.flexDirection = 'row-reverse';
    row.style.backgroundColor = '#222';
  });
  verify('mirrored skin');
  check(old === host() && editor.selectionStart === 1 && editor.selectionEnd === 3, 'focus');
  if (!child) {
    refs.tools[0].click();
    refs.close.click();
    check(helps === 1 && calls === 1, 'business and guarded originals');
    const green = keys()[2];
    const pointer = type => green.dispatchEvent(new PointerEvent(type,
      {bubbles:true, composed:true, pointerType:'mouse', pointerId:1, isPrimary:true, detail:1}));
    pointer('pointerdown');
    renderer.refresh(() => { refs.minimize.hidden = true; });
    verify('close + max', 'close,max');
    pointer('pointerup');
    pointer('click');
    check(calls === 1 && keys()[1] === green, 'stale press');
    renderer.render(() => { refs.minimize.hidden = false; refs.maximizeRestore.style.opacity = '0'; });
    verify('close + min', 'close,min');
    renderer.render(() => { refs.minimize.disabled = true; });
    check(keys()[1].disabled, 'disabled yellow');
    renderer.render(() => { refs.minimize.hidden = refs.close.hidden = true; });
    check(!keys().length && !host().offsetWidth && refs.tools[0].checkVisibility(), 'tools only');
  }
  renderer.refresh(() => build(!child, true, true));
  verify('rebuild and reversed DOM');
  const count = calls;
  stale.click();
  check(!old.isConnected && calls === count, 'retired key');
  renderer.refresh(() => {
    row.dir = 'rtl';
    row.style.flexDirection = 'row-reverse';
    row.style.justifyContent = 'space-evenly';
  });
  verify('mixed RTL');
  renderer.refresh(() => {
    row.style.display = child ? 'grid' : 'flex';
    row.style.gridTemplateColumns = 'auto 1fr';
    row.style.position = 'fixed';
    row.style.inset = '0 0 auto';
    row.style.paddingBlock = '0';
  });
  verify('in-place change');
  renderer.refresh(() => {
    row.dir = 'ltr';
    row.style.display = 'grid';
    row.style.gridTemplateColumns = '1fr auto';
    row.style.position = 'static';
  });
  verify('normal grid');
  renderer.render(() => build(false, false));
  verify('pure flex');
  const before = resolves;
  await frame();
  check(resolves === before, 'unexpected observer');
  if (child) {
    check(!(await win.isMaximizable()) && !(await win.isMinimizable()), 'owned capabilities');
    keys()[0].click();
    return;
  }
  for (const maximized of [true,false]) {
    keys()[2].click();
    await command;
    check(await win.isMaximized() === maximized, 'maximize/restore');
  }
  const beforeMinimize = host();
  keys()[1].click();
  await command;
  check(await win.isMinimized(), 'minimize');
  await win.unminimize();
  // Native restoration can finish before the WebView receives its resize.
  // Only the test waits for the WebView to have a usable viewport.
  const collapsed = () => !document.documentElement.clientWidth || innerHeight < row.clientHeight;
  if (collapsed()) {
    check(host() === beforeMinimize && group.inert, 'collapsed originals');
    const priorCalls = calls;
    keys()[0].click();
    check(priorCalls === calls, 'collapsed command');
    await new Promise(resolve => {
      function restored() {
        if (collapsed()) return;
        window.removeEventListener('resize', restored);
        resolve();
      }
      window.addEventListener('resize', restored);
    });
  }
  await frame();
  check(host() === beforeMinimize, 'replacement after minimize');
  verify('unminimize');
  let done;
  const closed = new Promise(resolve => { done = resolve; });
  await event.once('dialog-destroyed', done);
  await core.invoke('open_dialog');
  await closed;
  check(await win.isVisible(), 'owner lost');
  binding.dispose();
  check(!host() && !group.inert && refs.close.checkVisibility() &&
    getComputedStyle(row).paddingLeft === '10px' && renderer.render === prior[0] &&
    renderer.refresh === prior[1] && win.show === prior[2], 'release');
  await core.invoke('finish', {result:'PASS Tauri independent drag: main + owned, first show, flex/grid, tools, reverse, RTL, rebuild, disabled, compact, stale input, commands, disposal'});
}

run().catch(error => core.invoke('finish', {result:'FAIL '+win.label+' '+error.message+' '+error.stack}));
