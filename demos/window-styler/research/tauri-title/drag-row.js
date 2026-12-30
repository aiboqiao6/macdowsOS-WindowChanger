import {installTitleLayout} from './dom-title-layout.mjs';

const {window: api, core} = window.__TAURI__;
const win = api.getCurrentWindow();
const slot = document.querySelector('#slot');
const frame = () => new Promise(resolve => requestAnimationFrame(resolve));
const check = (ok, name) => { if (!ok) throw Error(name); };
const host = () => slot.querySelector('window-changer-lights');
const buttons = () => host()?.shadowRoot.querySelectorAll('button');

async function test() {
  const calls = [];
  let command, refs, resolves = 0;
  const row = document.createElement('div');
  row.setAttribute('data-tauri-drag-region', 'true');
  row.style.cssText = 'position:fixed;top:0;left:0;right:0;display:flex;align-items:center;justify-content:flex-end;' +
    'box-sizing:border-box;height:36px;padding-inline:8px;-webkit-app-region:drag';
  const originalStyle = row.style.cssText;
  function commands() {
    const group = document.createElement('div');
    group.style.cssText = 'display:flex;align-items:center;gap:4px;-webkit-app-region:no-drag';
    refs = {};
    for (const role of ['minimize','maximizeRestore','close']) {
      const b = refs[role] = document.createElement('button');
      b.title = role;
      b.innerHTML = '<svg><path d="M2 2L10 10"/></svg>';
      b.onclick = () => {
        calls.push(role);
        if (role === 'maximizeRestore') command = win.toggleMaximize();
        if (role === 'minimize') command = win.minimize();
      };
      group.append(b);
    }
    return group;
  }
  let group = commands();
  row.append(group);
  slot.replaceChildren(row);
  const binding = installTitleLayout(slot, {resolveButtons: r => {
    resolves++;
    return r === row ? refs : null;
  }});
  const ready = phase => {
    const bar = host();
    check(bar && buttons().length === 3 && bar.getBoundingClientRect().left === 0 &&
      getComputedStyle(row).paddingLeft === '0px' && getComputedStyle(row).paddingRight === '8px' &&
      group.inert && !group.checkVisibility() && row.children.length === 2,
      phase + ' ' + JSON.stringify({resolves, left:bar?.getBoundingClientRect().left,
        padding:getComputedStyle(row).paddingLeft, drag:getComputedStyle(row).webkitAppRegion,
        actions:getComputedStyle(group).webkitAppRegion, width:row.clientWidth, viewport:document.documentElement.clientWidth}));
  };
  ready('before show');
  await win.show();
  await frame();
  ready('first frame');
  const light = host(), oldClose = buttons()[0];
  const rect = oldClose.getBoundingClientRect();
  check(document.elementFromPoint(rect.left + rect.width/2, rect.top + rect.height/2) === light &&
    document.elementFromPoint(row.clientWidth/2, row.clientHeight/2) === row, 'drag area and light hits');
  const editor = document.querySelector('input');
  editor.focus();
  editor.setSelectionRange(1, 3);
  row.dir = 'rtl';
  await frame();
  ready('RTL');
  row.style.flexDirection = 'row-reverse';
  await frame();
  ready('reverse');
  check(light === host() && editor.selectionStart === 1 && editor.selectionEnd === 3, 'input selection');
  // The native window can change state without changing any command node.
  const green = buttons()[2];
  const input = type => green.dispatchEvent(new PointerEvent(type,
    {bubbles:true, composed:true, pointerType:'mouse', pointerId:1, isPrimary:true, detail:1}));
  for (const maximized of [true, false]) {
    input('pointerdown');
    const resized = new Promise(resolve => window.addEventListener('resize', resolve, {once:true}));
    await win.toggleMaximize();
    await resized;
    await frame();
    input('pointerup');
    input('click');
    check(!calls.length && buttons()[2] === green && host() === light && group.inert &&
      (await win.isMaximized()) === maximized, 'held green undid native state change');
  }
  input('pointerdown');
  input('pointerup');
  input('click');
  await command;
  check(await win.isMaximized(), 'maximize');
  buttons()[2].click();
  await command;
  check(!(await win.isMaximized()), 'restore');
  buttons()[1].click();
  await command;
  check(await win.isMinimized(), 'minimize');
  await win.unminimize();
  await frame();
  ready('window restored');
  const prior = group;
  group = commands();
  prior.replaceWith(group);
  await frame();
  ready('new group');
  oldClose.click();
  buttons()[0].click();
  check(!prior.inert && calls.join(',') === 'maximizeRestore,maximizeRestore,minimize,close', 'stale action or duplicate');
  group.remove();
  await frame();
  check(!host() && !group.inert && getComputedStyle(row).paddingLeft === '8px', 'decorated mode');
  row.append(group);
  await frame();
  ready('return to custom title');
  row.style.left = '10px';
  row.style.right = '-10px';
  await frame();
  check(!host() && !group.inert && group.checkVisibility(), 'same-width offset rejected');
  row.style.left = row.style.right = '0px';
  row.setAttribute('data-tauri-drag-region', 'false');
  await frame();
  check(!host() && !group.inert, 'not a drag row');
  row.setAttribute('data-tauri-drag-region', 'true');
  row.style.justifyContent = 'center';
  await frame();
  ready('centered drag row');
  row.style.justifyContent = 'safe right';
  await frame();
  ready('right aligned drag row');
  row.style.cssText = originalStyle;
  row.removeAttribute('dir');
  await frame();
  ready('restyled');
  const help = document.createElement('button');
  group.append(help);
  await frame();
  check(!host() && !group.inert && help.checkVisibility(), 'other action protected');
  let helps = 0;
  help.onclick = () => ++helps;
  help.focus();
  refs.tools = [help];
  binding.refresh();
  function mixed() {
    check(host()?.getBoundingClientRect().left === 0 && buttons().length === 3 &&
      !group.inert && help.checkVisibility() && !help.inert && help.parentElement === group &&
      [refs.close,refs.minimize,refs.maximizeRestore].every(b => b.inert && !b.checkVisibility()),
      'mixed row and original command suppression');
  }
  mixed();
  check(document.activeElement === help, 'mixed focus');
  const count = calls.length;
  refs.close.click();
  help.click();
  check(helps === 1 && calls.length === count, 'only the original tool is live');
  row.dir = 'rtl';
  await frame();
  mixed();
  buttons()[0].click();
  check(calls.length === count + 1 && calls.at(-1) === 'close', 'mixed red');
  const retired = buttons()[0];
  refs.tools = [refs.close];
  retired.click();
  check(!host() && !refs.close.inert && calls.length === count + 1, 'overlapping tool rejected');
  refs.tools = [help];
  binding.refresh();
  mixed();
  row.removeAttribute('dir');
  delete refs.tools;
  help.remove();
  await frame();
  ready('remaining controls');
  // A theme can withdraw the draggable surface while all sizes stay fixed.
  const stale = buttons()[0], callsBefore = calls.length;
  const skin = document.createElement('style');
  skin.textContent = '#slot > [data-tauri-drag-region] { -webkit-app-region:no-drag !important }';
  document.head.append(skin);
  stale.click();
  check(!host() && !group.inert && group.checkVisibility() && calls.length === callsBefore &&
    getComputedStyle(row).paddingLeft === '8px', 'lost drag surface returned before dispatch');
  skin.remove();
  await Promise.resolve();
  ready('original drag surface restored before render');
  stale.click();
  check(calls.length === callsBefore && editor.selectionStart === 1 && editor.selectionEnd === 3,
    'retired skin command and input');
  await frame();
  const initial = resolves;
  let writes = 0;
  const observer = new MutationObserver(records => { writes += records.length; });
  observer.observe(row,{attributes:true, childList:true, subtree:true});
  await new Promise(resolve => setTimeout(resolve, 450));
  observer.disconnect();
  check(!writes && initial === resolves, 'idle ' + writes + ' / ' + (resolves - initial));
  binding.dispose();
  check(!host() && !group.inert && group.checkVisibility() && row.style.cssText === originalStyle &&
    getComputedStyle(row).paddingLeft === '8px', 'original row and padding restored');
  // A separate growing drag element uses the original physical inset too.
  row.removeAttribute('data-tauri-drag-region');
  row.style.cssText = 'width:100%;display:flex;justify-content:flex-end;box-sizing:border-box;padding:10px;height:36px';
  const region = document.createElement('div');
  region.style.flex = 'auto';
  region.setAttribute('data-tauri-drag-region','true');
  row.prepend(region);
  const separate = installTitleLayout(slot,{resolveButtons: () => refs});
  check(host()?.getBoundingClientRect().left === 0 && getComputedStyle(row).paddingLeft === '0px' &&
    region.clientWidth && getComputedStyle(row).paddingRight === '10px', 'flush edge in separate-drag title');
  group.insertBefore(help, refs.close);
  refs.tools = [help];
  await frame();
  mixed();
  help.click();
  check(helps === 2 && region.clientWidth, 'separate drag and interleaved tool');
  separate.dispose();
  check(refs.close.checkVisibility() && !refs.close.inert && help.checkVisibility(), 'mixed release');
  check(getComputedStyle(row).paddingLeft === '10px' && region.parentNode === row, 'separate drag release');
  return 'PASS Tauri mixed tools, focus, mirrored commands, overlap rejection, full drag row before show and first frame, RTL, reverse, input, hits, held green cancelled across native maximize and restore, fresh maximize/restore/minimize, close and stale roles, decorated mode, offset, center, extra action, stylesheet drag handoff before dispatch, 450ms idle writes=0 resolves=0, separate drag inset and release';
}

test().then(result => core.invoke('finish',{result})).catch(error =>
  core.invoke('finish',{result:'FAIL '+error.message+' '+error.stack}));
