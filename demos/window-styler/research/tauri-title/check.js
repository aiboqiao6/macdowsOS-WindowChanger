import {installTitleLayout} from './dom-title-layout.mjs';
const {window:api, core} = window.__TAURI__;
const win = api.getCurrentWindow();
const slot = document.querySelector('#slot'), title = slot.firstElementChild;
const group = title.querySelector('.controls'), drag = title.querySelector('[data-tauri-drag-region]');
const [min, max, close] = group.children;
const host = () => slot.querySelector('window-changer-lights');
const keys = () => host()?.shadowRoot.querySelectorAll('button');
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
const check = (value, name) => { if (!value) throw Error(name); };
function layout(count = 3) {
  const style = title.computedStyleMap();
  check(host() && keys().length === count && host().getBoundingClientRect().left === 0,
    'grid placement ' + style.get('grid-template-columns') + ' / ' + style.get('grid-template-rows') +
    ' / ' + getComputedStyle(drag).gridColumn + ' / ' + getComputedStyle(group).gridRow);
  check(group.inert && !group.checkVisibility() && drag.clientWidth && drag.parentElement === title, 'original controls');
}
function testHidden(buttons) {
  let received = 0;
  const reject = event => { ++received; event.stopImmediatePropagation(); };
  for (const button of buttons) {
    button.addEventListener('click', reject, true);
    button.click();
    button.querySelector('svg').dispatchEvent(new MouseEvent('click',{bubbles:true}));
    button.removeEventListener('click', reject, true);
  }
  check(received === 0, 'hidden commands reached handler ' + received);
}
async function dialog() {
  min.remove();
  max.remove();
  close.onclick = () => win.close();
  title.style.gridTemplateColumns = 'minmax(0, 1fr) max-content';
  title.style.justifyContent = 'center';
  title.dir = 'rtl';
  const binding = installTitleLayout(slot);
  layout(1);
  check(!await win.isVisible() && !await win.isMaximizable() && !await win.isMinimizable(), 'dialog capabilities');
  await win.show();
  await frame();
  layout(1);
  testHidden([close]);
  title.dir = 'ltr';
  group.replaceChildren(max);
  await frame();
  check(!host() && !group.inert && group.checkVisibility(), 'incomplete dialog rebuild');
  group.replaceChildren(close);
  await frame();
  layout(1);
  binding.dispose();
  check(!group.inert && close.checkVisibility() && getComputedStyle(title).justifyContent === 'center' &&
    title.computedStyleMap().get('grid-template-columns').toString() === 'minmax(0px, 1fr) max-content', 'restore dialog');
  installTitleLayout(slot);
  layout(1);
  keys()[0].click();
}

async function main() {
  const calls = [];
  let command;
  const run = (name, fn) => {
    calls.push(name);
    command = fn();
  };
  min.onclick = () => run('min', () => win.minimize());
  max.onclick = () => run('toggle', () => win.toggleMaximize());
  close.onclick = () => run('close', () => win.close());
  document.querySelector('#help').onclick = () => calls.push('help');
  const binding = installTitleLayout(slot);
  layout();
  await win.show();
  await frame();
  layout();
  testHidden([min, max, close]);
  const originalHost = host();
  title.style.justifyContent = 'center';
  for (const track of ['auto', '1fr', 'minmax(0px, 1fr)']) {
    title.style.gridTemplateColumns = track + ' max-content';
    await frame();
    layout();
    check(host() === originalHost && title.computedStyleMap().get('grid-template-columns').toString() ===
      'max-content ' + track && drag.clientWidth + host().offsetWidth === title.clientWidth, 'theme ' + track);
  }
  title.style.removeProperty('grid-template-columns');
  title.style.removeProperty('justify-content');
  let markClosed;
  const closed = new Promise(resolve => { markClosed = resolve; });
  await window.__TAURI__.event.once('dialog-destroyed', markClosed);
  await core.invoke('open_dialog');
  await closed;
  check(await win.isVisible(), 'parent still open');
  layout();
  const editor = document.querySelector('input');
  editor.focus();
  editor.value = 'edited';
  min.disabled = true;
  title.dir = 'rtl';
  await frame();
  layout();
  check(keys()[1].disabled && document.activeElement === editor, 'ability and focus');
  title.style.justifyContent = 'start';
  await frame();
  check(host()?.getBoundingClientRect().left === 0, 'RTL start inset ' + host()?.getBoundingClientRect().left);
  title.style.removeProperty('justify-content');
  const staleRed = keys()[0];
  let stale = 0;
  const block = e => { ++stale; e.stopImmediatePropagation(); };
  close.addEventListener('click',block,true);
  drag.setAttribute('data-tauri-drag-region','false');
  staleRed.click();
  check(!host() && !group.inert && stale === 0, 'withdrawn drag surface before dispatch');
  drag.setAttribute('data-tauri-drag-region','true');
  await frame();
  layout();
  drag.style.pointerEvents = 'none';
  await frame();
  check(!host() && group.checkVisibility(), 'inactive drag target');
  drag.style.removeProperty('pointer-events');
  await frame();
  layout();
  staleRed.click();
  check(stale === 0, 'retired red');
  close.removeEventListener('click',block,true);
  keys()[1].click();
  min.disabled = false;
  title.dir = 'ltr';
  max.title = 'Restore';
  await frame();
  check(keys()[2].title === 'Restore' && !keys()[1].disabled, 'refresh');
  keys()[2].click();
  await command;
  check(await win.isMaximized(), 'maximize');
  keys()[2].click();
  await command;
  check(!(await win.isMaximized()), 'restore');
  const beforeMinimize = host();
  keys()[1].click();
  await command;
  check(await win.isMinimized(), 'minimize');
  await win.unminimize();
  // WebView2 can report a nonzero minimized viewport shorter than the title.
  const collapsed = () => !document.documentElement.clientWidth || innerHeight < title.clientHeight;
  if (collapsed()) {
    check(beforeMinimize === host() && group.inert, 'retained while collapsed');
    const previous = calls.length;
    keys()[0].click();
    check(calls.length === previous, 'no command while collapsed');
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
  layout();
  check(beforeMinimize === host(), 'same grid after minimize');
  document.querySelector('#help').click();
  const extra = document.createElement('button');
  let tools = 0;
  extra.onclick = () => ++tools;
  group.append(extra);
  // The framework can invoke an unrelated action before mutation delivery.
  extra.click();
  await frame();
  check(!host() && !group.inert && group.checkVisibility(), 'ambiguous group');
  check(tools === 1, 'new toolbar command during rebuild ' + tools);
  extra.remove();
  await frame();
  layout();
  title.style.insetInline = '2rem -2rem';
  await frame();
  check(title.clientWidth === document.documentElement.clientWidth && !host() && !group.inert &&
    group.checkVisibility(), 'offset pinned grid of unchanged width');
  title.style.removeProperty('inset-inline');
  title.style.insetBlockStart = '3rem';
  await frame();
  check(!host() && !group.inert, 'grid below top edge');
  title.style.removeProperty('inset-block-start');
  await frame();
  layout();
  title.style.gridTemplateColumns = '1fr 1fr';
  await frame();
  check(!host() && !group.inert, 'other grid');
  title.style.removeProperty('grid-template-columns');
  await frame();
  layout();
  let cancel;
  const veto = new Promise(resolve => { cancel = resolve; });
  const unlisten = await win.onCloseRequested(event => { event.preventDefault(); cancel(); });
  keys()[0].click();
  await veto;
  unlisten();
  check(await win.isVisible() && calls.join(',') === 'toggle,toggle,min,help,close', 'single commands and veto');
  const writes = [];
  const observer = new MutationObserver(records => writes.push(...records));
  observer.observe(slot, {subtree:true, childList:true, attributes:true});
  await new Promise(resolve => setTimeout(resolve, 450));
  observer.disconnect();
  check(!writes.length, 'idle DOM writes ' + writes.length);
  binding.dispose();
  check(!host() && !group.inert && group.checkVisibility() && editor.value === 'edited' &&
      title.computedStyleMap().get('grid-template-columns').toString() === 'auto max-content', 'restore original');
  // A component-style flex header with an expanding drag area, host refs
  // instead of IDs and the host's own symmetric content insets.
  const row = document.createElement('header');
  row.style.cssText = 'width:100%;box-sizing:border-box;display:flex;height:36px;padding:10px;justify-content:flex-end';
  const region = drag.cloneNode(false);
  region.style.flex = '1 1 auto';
  const icons = document.createElement('div');
  icons.style.cssText = 'display:flex;gap:8px;align-items:center';
  const refs = {};
  const log = [];
  function button(role) {
    const b = document.createElement('button');
    b.type = 'button';
    b.tabIndex = 0;
    b.innerHTML = '<svg><circle cx="6" cy="6" r="5"/></svg><span></span>';
    b.onclick = () => log.push(role);
    return refs[role] = b;
  }
  icons.append(button('maximizeRestore'), button('close'), button('minimize'));
  row.append(region, icons);
  slot.replaceChildren(row);
  refs.minimize.focus();
  check(document.activeElement === refs.minimize, 'mapped focus before install');
  let resolved = 0;
  const flex = installTitleLayout(slot, {resolveButtons: current => {
    ++resolved;
    return current === row ? refs : null;
  }});
  function flexReady() {
    check(host() && keys().length === 3 && icons.inert && !icons.checkVisibility() && region.clientWidth &&
      host().getBoundingClientRect().left === 0 && getComputedStyle(row).paddingLeft === '0px',
      'mapped title edge ' + JSON.stringify({resolved, left:host()?.getBoundingClientRect().left,
        padding:getComputedStyle(row).paddingLeft, width:row.clientWidth, viewport:document.documentElement.clientWidth,
        region:[region.clientWidth,region.clientHeight], group:icons.inert, count:keys()?.length}));
  }
  flexReady();
  check(host().shadowRoot.activeElement === keys()[1], 'yellow handoff with reordered sources');
  testHidden(icons.children);
  for (const light of keys()) light.click();
  check(log.join(',') === 'close,minimize,maximizeRestore', 'host button refs');
  row.dir = 'rtl';
  const prior = refs.close;
  const flexStrip = host(), [oldRed, sameYellow, sameGreen] = keys();
  prior.replaceWith(button('close'));
  await frame();
  flexReady();
  oldRed.click();
  check(host() === flexStrip && keys()[0] !== oldRed && keys()[1] === sameYellow &&
    keys()[2] === sameGreen && log.length === 3, 'only the replaced close key retires');
  refs.close.disabled = true;
  await frame();
  check(keys()[0].disabled, 'replaced button disabled');
  keys()[2].focus();
  row.style.justifyContent = 'center';
  await frame();
  flexReady();
  check(host() === flexStrip && host().shadowRoot.activeElement === sameGreen, 'center retains focus');
  for (const align of ['start', 'safe right', 'end']) {
    row.style.justifyContent = align;
    await frame();
    flexReady();
    check(host() === flexStrip && host().shadowRoot.activeElement === sameGreen, align + ' retains focus');
  }
  row.style.flexWrap = 'wrap';
  await frame();
  check(!host() && !icons.inert && icons.checkVisibility(), 'decline wrapping row');
  row.style.flexWrap = '';
  check(document.activeElement === refs.maximizeRestore, 'focus during fallback');
  row.style.justifyContent = 'flex-end';
  await frame();
  flexReady();
  const retained = host(), [red, , green] = keys();
  check(host().shadowRoot.activeElement === green, 'focus restored after fallback');
  refs.minimize.remove();
  delete refs.minimize;
  await frame();
  check(host() === retained && keys()?.length === 2 && keys()[0] === red && keys()[1] === green && keys()[0].disabled && keys()[1].title === '最大化或还原', 'sparse roles');
  keys()[1].click();
  check(log.join(',') === 'close,minimize,maximizeRestore,maximizeRestore', 'sparse command identity');
  refs.maximizeRestore.remove();
  await frame();
  check(!host() && !icons.inert, 'stale reference');
  delete refs.maximizeRestore;
  flex.refresh();
  check(keys()?.length === 1 && keys()[0].disabled, 'flex close only');
  flex.dispose();
  check(!host() && !icons.inert && refs.close.disabled && region.parentElement === row, 'mapped cleanup');
  return 'PASS Tauri RTL start, centered auto/1fr/minmax tracks and mirrored child, withdrawn and restored Grid drag target, 14 hidden button and SVG activations blocked, new toolbar command=1, reordered focus and fallback, owned dialog close-only before show, rebuild, original close and parent survival, retained Flex keys, retired close, sparse Flex roles, stale ref, shifted pinned grid rejection and recovery, grid before show and retained through minimize, RTL, drag element, original commands, veto, input, mutations, idle writes=0, flex refs, replacement, centered and end-aligned flex, wrap fallback and release';
}
(win.label === 'dialog' ? dialog() : main().then(result => core.invoke('finish', {result}))).catch(e => core.invoke('finish', {result:'FAIL ' + e.message + ' ' + e.stack}));
