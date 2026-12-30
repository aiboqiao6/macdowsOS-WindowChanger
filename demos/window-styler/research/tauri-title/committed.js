import {installTauriDragTitle} from './dom-title-layout.mjs';

const {window:api, core, event} = window.__TAURI__;
const win = api.getCurrentWindow(), child = win.label === 'dialog';
const slot = document.querySelector('#slot'), editor = document.querySelector('main input');
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
function check(ok, message) { if (!ok) throw Error(message); }

async function test() {
  let row, group, refs, command, resolutions = 0, helps = 0;
  const host = () => slot.querySelector('window-changer-lights');
  const keys = () => [...host().shadowRoot.children];
  function build() {
    row = document.createElement('header');
    row.setAttribute('data-tauri-drag-region','');
    row.style.cssText = 'display:flex;position:fixed;inset:0 0 auto;height:36px;padding-inline:8px;' +
      'box-sizing:border-box;align-items:center;justify-content:flex-end;-webkit-app-region:drag';
    group = document.createElement('div');
    group.style.cssText = 'display:flex;-webkit-app-region:no-drag';
    const button = (title, action) => {
      const b = document.createElement('button');
      b.title = b.textContent = title;
      b.onclick = () => { command = action(); };
      group.append(b);
      return b;
    };
    refs = {};
    if (!child) {
      refs.minimize = button('Minimize', () => win.minimize());
      refs.tools = [button('Help', () => ++helps)];
      refs.maximizeRestore = button('Maximize', () => win.toggleMaximize());
    }
    refs.close = button('Close', () => win.close());
    row.append(group);
    slot.replaceChildren(row);
  }
  function verify(stage) {
    check(host() && slot.querySelectorAll('window-changer-lights').length === 1 &&
      host().getBoundingClientRect().left === 0 && keys().length === (child ? 1 : 3) &&
      !refs.close.checkVisibility() && (child ? group.inert : refs.close.inert), stage);
    const colors = ['rgb(255, 95, 87)','rgb(255, 189, 46)','rgb(40, 200, 64)'];
    keys().forEach((key,i) => {
      const dot = getComputedStyle(key,'::before');
      check(dot.width === '12px' && dot.height === '12px' && dot.borderRadius === '50%' &&
        dot.backgroundColor === colors[i] && key.offsetWidth === 20, stage + ' lamp ' + i);
    });
  }
  const renderer = {render:write => write()};
  const originalRender = renderer.render, originalShow = win.show;
  const binding = installTauriDragTitle(slot,{
    renderer, win,
    resolveButtons:r => { ++resolutions; return r === row ? refs : null; }
  });
  let rejected = false;
  try { await win.show(); } catch { rejected = true; }
  check(rejected && !(await win.isVisible()), 'incomplete creation escaped');
  renderer.render(build);
  verify('before show');
  await win.show();
  await frame();
  verify('first frame');
  const old = host(), stale = keys()[0];
  editor.focus();
  editor.setSelectionRange(1,3);
  renderer.render(() => { row.dir = 'rtl'; row.style.backgroundColor = '#333'; });
  verify('synchronous skin');
  check(old === host() && editor.selectionStart === 1 && editor.selectionEnd === 3, 'skin changed focus');
  renderer.render(build);
  verify('replacement');
  stale.click();
  check(command === undefined && !old.isConnected, 'retired close');
  if (child) {
    keys()[0].click();
    return;
  }
  const before = resolutions;
  await frame();
  check(resolutions === before, 'unexpected layout watcher');
  refs.tools[0].click();
  check(helps === 1 && refs.tools[0].checkVisibility(), 'tool lost');
  renderer.render(() => { refs.maximizeRestore.disabled = true; });
  check(keys()[2].disabled, 'disabled state');
  renderer.render(() => { refs.maximizeRestore.disabled = false; });
  for (const state of [true,false]) {
    keys()[2].click();
    await command;
    check(await win.isMaximized() === state, 'maximize/restore');
  }
  keys()[1].click();
  await command;
  check(await win.isMinimized(), 'minimize');
  await win.unminimize();
  await frame();
  verify('restore');
  let done;
  const closed = new Promise(resolve => { done = resolve; });
  await event.once('dialog-destroyed', done);
  await core.invoke('open_dialog');
  await closed;
  check(await win.isVisible(), 'owner lost');
  binding.dispose();
  check(renderer.render === originalRender && win.show === originalShow, 'method restoration');
  check(!host() && !refs.close.inert && refs.close.checkVisibility(), 'dispose');
  await core.invoke('finish',{result:'PASS Tauri committed fixed drag title, first show, skin, tools, rebuild, commands, owned close, disposal'});
}
test().catch(error => core.invoke('finish',{result:'FAIL '+win.label+' '+error.message+' '+error.stack}));
