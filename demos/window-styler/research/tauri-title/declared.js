import {installTitleLayout} from './dom-title-layout.mjs';

// Same markup and render paths on WRY and Electron. Only the fixture
// knows the platform commands. The title receives no command resolver.
const native = window.__TAURI__, electron = !native;
const win = native?.window.getCurrentWindow();
const child = electron ? location.search === '?dialog' : win.label === 'dialog';
const locate = () => document.querySelector('#slot');
const row = () => locate().querySelector('header');
const group = () => row().querySelector('.controls');
const strip = () => locate()?.querySelector('window-changer-lights');
const keys = () => [...(strip()?.shadowRoot.children ?? [])];
const check = (ok, why) => { if (!ok) throw Error(why); };
const marker = electron ? 'data-window-drag' : 'data-tauri-drag-region';
let calls = 0, command, helps = 0, resolves = 0;
function wire(container) {
  for (const button of container.querySelectorAll('button')) {
    const name = button.dataset.windowAction ?? button.id.slice(9);
    button.onclick = () => {
      if (button.hasAttribute('data-window-tool')) { ++helps; return; }
      ++calls;
      if (electron) command = fixture.command(name);
      else command = name === 'close' ? win.close() :
        name === 'minimize' ? win.minimize() : win.toggleMaximize();
    };
  }
}
const renderer = {
  render(kind) {
    const slot = document.createElement('div');
    slot.id = 'slot';
    const header = slot.appendChild(document.createElement('header'));
    header.style.cssText = 'display:flex;height:36px;position:fixed;inset:0 0 auto;box-sizing:border-box;padding-inline:6px;justify-content:flex-end';
    if (kind === 'fixed') {
      header.setAttribute(marker,'');
      header.style.webkitAppRegion = 'drag';
    } else {
      const drag = header.appendChild(document.createElement('div'));
      drag.setAttribute(marker,'');
      drag.style.cssText = 'flex:auto;-webkit-app-region:drag';
      drag.textContent = 'Title';
      if (kind === 'grid') {
        header.style.display = 'grid';
        header.style.gridTemplateColumns = '1fr max-content';
      }
    }
    const controls = header.appendChild(document.createElement('div'));
    controls.className = 'controls';
    controls.style.cssText = 'display:flex;-webkit-app-region:no-drag';
    for (const role of child ? ['help','close'] : ['maximize-restore','help','close','minimize']) {
      const button = controls.appendChild(document.createElement('button'));
      button.type = 'button';
      button.textContent = '•';
      if (role === 'help') button.setAttribute('data-window-tool','');
      else if (kind === 'fixed') button.id = 'titlebar-' + role.split('-')[0];
      else button.dataset.windowAction = role;
    }
    wire(slot);
    const current = locate();
    if (current) current.replaceWith(slot);
    else document.body.prepend(slot);
    return slot;
  },
  refresh() {
    const fresh = locate().cloneNode(true);
    wire(fresh);
    locate().replaceWith(fresh);
  },
  applyTheme(dir) { document.documentElement.dir = dir; },
  layout(fn) { return fn(); }
};
async function run() {
  window.MutationObserver = window.ResizeObserver = class {
    constructor() { throw Error('observer on commit path'); }
  };
  locate().remove();
  const original = {...renderer};
  const options = electron ? {renderer,kind:'drag',getZoomFactor:()=>fixture.zoom()} : {renderer,win};
  const binding = installTitleLayout(() => { ++resolves; return locate(); },options);
  check(!binding.ready(),'empty title');
  const current = child ? 1 : 3;
  function verify(stage) {
    const list = keys();
    check(binding.ready() && list.length === current &&
      locate().querySelectorAll('window-changer-lights').length === 1,stage+' lights');
    const factor=electron?fixture.zoom():1;
    check(list.every((b,i)=>b.offsetWidth === 20 &&
      Math.abs(b.getBoundingClientRect().width*factor-20)<0.1 &&
      getComputedStyle(b,'::before').width === '12px' && Math.abs(b.getBoundingClientRect().left*factor - i*20) < 1),
      stage+' edge');
    check([...group().children].every(b=>b.hasAttribute('data-window-tool') ?
      b.checkVisibility() && !b.inert : !b.checkVisibility() && b.inert),stage+' originals');
  }
  for (const kind of ['fixed','flex','grid']) {
    const before = resolves;
    const slot = renderer.layout(() => { renderer.applyTheme('ltr'); return renderer.render(kind); });
    check(slot === locate() && resolves === before + 1,'nested layout');
    verify(kind);
    if (kind === 'fixed') {
      if (electron) await fixture.command('ready');
      else await win.show();
    }
    const old = keys()[0];
    renderer.applyTheme('rtl');
    verify('rtl '+kind);
    renderer.refresh();
    verify('deep clone '+kind);
    check(!old.isConnected && !slot.querySelector('[inert]') && !slot.querySelector('window-changer-lights'),'previous slot');
    old.click();
    check(!calls,'stale action');
    const help = group().querySelector('[data-window-tool]');
    help.click();
    renderer.layout(() => { help.removeAttribute('data-window-tool'); });
    check(!binding.ready() && !strip() && !group().querySelector('[inert]'),'unknown tool');
    renderer.layout(() => help.setAttribute('data-window-tool',''));
    verify('tool return '+kind);
    const close = group().querySelector('#titlebar-close,[data-window-action=close]');
    renderer.layout(() => { close.dataset.windowAction = 'minimize'; });
    check(!strip() && !close.inert, 'ambiguous command');
    renderer.layout(() => { if (kind === 'fixed') delete close.dataset.windowAction; else close.dataset.windowAction = 'close'; });
    verify('command return '+kind);
  }
  check(helps === 3 && !calls && document.adoptedStyleSheets.length === 1,'business');
  const count = resolves;
  await new Promise(resolve=>requestAnimationFrame(resolve));
  check(resolves === count,'idle work');
  if (!electron) {
    const handoff = win.setDecorations(true);
    renderer.render('fixed');
    check(!strip(),'pending native transition');
    await handoff;
    check(!binding.ready() && !strip() && !locate().checkVisibility(),'native frame');
    renderer.refresh();
    check(!strip() && !locate().checkVisibility(),'native clone');
    await win.setDecorations(false);
    verify('switch back');
  }
  if (child) {
    keys()[0].click();
    await command;
    if (electron) fixture.report({child,helps,calls,zoom:fixture.zoom()});
    return;
  }
  for (const state of [true,false]) {
    keys()[2].click();
    await command;
    if (!electron) check(await win.isMaximized() === state,'toggle');
  }
  if (electron) {
    keys()[1].click();
    await command;
    keys()[0].click();
    await command;
  } else {
    let done;
    const closed = new Promise(resolve=>{done=resolve;});
    await native.event.once('dialog-destroyed',done);
    await native.core.invoke('open_dialog');
    await closed;
  }
  renderer.layout(() => locate().remove());
  check(!binding.ready() && !document.adoptedStyleSheets.length,'removed');
  renderer.render('flex');
  verify('new slot');
  binding.dispose();
  check(!strip() && !group().querySelector('[inert]') && !document.adoptedStyleSheets.length &&
    Object.keys(original).every(key => renderer[key] === original[key]),'dispose');
  if (electron) fixture.report({child,helps,calls,zoom:fixture.zoom()});
  else await native.core.invoke('finish',{result:'PASS Tauri declared: owner + dialog, fixed/flex/grid, IDs, roles, tools, nested render, deep clone, theme, RTL, conflicts, decoration handoff, real commands, cleanup'});
}
run().catch(error => {
  if (electron) fixture.report({error:error.stack});
  else native.core.invoke('finish',{result:'FAIL '+win.label+' '+error.message+' '+error.stack});
});
