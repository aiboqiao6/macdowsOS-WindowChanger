import {installElectronHeader} from '../../dom-title-layout.mjs';
const role = new URLSearchParams(location.search).get('role');
const header = document.querySelector('header'), checks = [];
let rail = header.firstElementChild, request, disabled = false, revision = 0;
function check(value, name) {
  if (!value) throw Error(name);
  checks.push(name);
}
const close = () => { request = fixture.command('close'); };
const toggle = () => { request = fixture.command('toggle'); };
const minimize = () => { request = fixture.command('minimize'); };
const keys = () => [...header.querySelector('window-changer-lights').shadowRoot.children];
async function press(i, expected) {
  request = null;
  keys()[i].click();
  check(await request === expected, expected);
}
async function test() {
  check(!navigator.windowControlsOverlay?.visible, 'no native overlay');
  const {dispose, refresh} = installElectronHeader(header, () => ({
    rail, overlayRemoved:true, close, revision, disabled:{close:disabled},
    ...(role === 'main' ? {minimize, maximizeRestore:toggle} : {})
  }));
  const red = keys()[0];
  check(keys().length === (role === 'main' ? 3 : 1), 'initial roles');
  let menu = 0, drag = 0;
  rail.querySelector('button').onclick = () => menu++;
  header.onmousedown = () => drag++;
  for (const dir of ['ltr','rtl']) for (const flow of ['row','row-reverse']) {
    header.dir = dir;
    header.style.flexDirection = flow;
    await Promise.resolve();
    check(keys()[0] === red && red.getBoundingClientRect().left === 8, dir + ' ' + flow);
    rail.querySelector('button').click();
  }
  red.dispatchEvent(new MouseEvent('mousedown', {bubbles:true,composed:true}));
  check(menu === 4 && !drag, 'business controls and drag');
  disabled = true;
  refresh();
  red.click();
  check(red.disabled && !request, 'disabled');
  disabled = false;
  const old = rail;
  rail = old.cloneNode(true);
  rail.className = 'tabs';
  old.replaceWith(rail);
  revision++;
  await Promise.resolve();
  red.click();
  check(!request && !red.isConnected && keys()[0].getBoundingClientRect().left === 8, 'rail rebuilt');
  rail.style.display = 'block';
  await Promise.resolve();
  check(!header.querySelector('window-changer-lights'), 'skin handoff');
  rail.style.removeProperty('display');
  await Promise.resolve();
  check(keys()[0].getBoundingClientRect().left === 8, 'skin recovered');
  // A responsive title can switch the outer row without touching its
  // children. Keep the business rail, its selection and the same buttons.
  const retained=keys()[0];
  const search=rail.appendChild(document.createElement('input'));
  search.value='Search field';
  search.focus();
  search.setSelectionRange(2,6);
  const skin=document.head.appendChild(document.createElement('style'));
  for (const dir of ['ltr','rtl']) {
    header.dir=dir;
    skin.textContent='header {display:grid;grid-template-rows:100%;grid-template-columns:'+
      (dir==='ltr'?'auto minmax(0,1fr)':'minmax(0,1fr) auto')+'}';
    await Promise.resolve();
    check(keys()[0]===retained && retained.getBoundingClientRect().left===8 &&
          rail.getBoundingClientRect().left>=keys().at(-1).getBoundingClientRect().right &&
          document.activeElement===search && search.selectionStart===2 && search.selectionEnd===6,
          'outer grid preserves rail '+dir);
    rail.style.gridColumn=dir==='ltr'?'2':'1';
    await Promise.resolve();
    check(keys()[0]===retained && retained.getBoundingClientRect().left===8,'explicit business column '+dir);
    rail.style.gridColumn='';
  }
  for (const dir of ['ltr','rtl']) {
    header.dir=dir;
    skin.textContent='header {display:grid;grid-template-rows:100%;grid-template-columns:max-content max-content;justify-content:center}';
    await Promise.resolve();
    const middle=rail.getBoundingClientRect();
    check(keys()[0]===retained && retained.getBoundingClientRect().left===8 &&
          Math.abs(middle.left+middle.right-header.clientWidth)<1 && search.selectionStart===2,
          'centered content-sized tracks keep rail centered '+dir);
    skin.textContent='header {display:grid;grid-template-rows:100%;grid-template-columns:1fr auto 1fr} nav {grid-column:2}';
    await Promise.resolve();
    check(keys()[0]===retained && retained.getBoundingClientRect().left===8 &&
          getComputedStyle(rail).gridColumnStart==='2','three-track centered rail '+dir);
  }
  skin.remove();
  await Promise.resolve();
  check(keys()[0]===retained && retained.getBoundingClientRect().left===8,'sheet removal restores flex');
  const pair=document.createElement('header');
  pair.setAttribute('data-tauri-drag-region','');
  const tools=pair.appendChild(document.createElement('nav'));
  tools.textContent='Tools';
  header.after(pair);
  rail.style.flex='0 1 auto';
  tools.style.flex='0 1 auto';
  header.style.justifyContent='center';
  pair.style.justifyContent='space-evenly';
  const peer=installElectronHeader(pair,()=>({rail:tools,overlayRemoved:true,close}));
  const peerRed=pair.querySelector('window-changer-lights').shadowRoot.firstElementChild;
  for (const dir of ['ltr','rtl']) {
    header.dir=dir;
    pair.dir=dir==='ltr'?'rtl':'ltr';
    await Promise.resolve();
    const center=node=>{
      const box=node.getBoundingClientRect();
      return Math.abs(box.left+box.right-header.clientWidth)<1;
    };
    check(keys()[0]===retained && retained.getBoundingClientRect().left===8 &&
          peerRed.getBoundingClientRect().left===8 && center(rail) && center(tools) &&
          document.activeElement===search && search.selectionStart===2,'independent flex centers '+dir);
  }
  pair.style.justifyContent='space-between';
  await Promise.resolve();
  check(getComputedStyle(pair).display==='flex' && getComputedStyle(header).display==='grid' &&
        peerRed.isConnected && keys()[0]===retained,'one rail can leave centered mode');
  peer.dispose();
  pair.remove();
  header.style.justifyContent='';
  rail.style.flex='';
  await Promise.resolve();
  check(getComputedStyle(header).display==='flex' && !peerRed.isConnected && retained.isConnected &&
        !retained.getRootNode().host.hasAttribute('data-balance-rail'),'temporary rail styles released');
  const shifted=document.createElement('section');
  shifted.style.translate='12px';
  header.before(shifted);
  shifted.append(header);
  await Promise.resolve();
  retained.click();
  check(!request && !retained.isConnected && !header.querySelector('window-changer-lights'),'offset ancestor releases title');
  shifted.before(header);
  shifted.remove();
  await Promise.resolve();
  check(keys()[0]!==retained && keys()[0].getBoundingClientRect().left===8,'full-width ancestor returns');
  const rules=document.head.appendChild(document.createElement('style'));
  rules.textContent='header {padding-left:20px}';
  await Promise.resolve();
  check(!header.querySelector('window-changer-lights'),'sheet padding handoff');
  rules.remove();
  await Promise.resolve();
  check(keys()[0].getBoundingClientRect().left===8,'sheet recovery without resize');
  if (role === 'main') {
    await press(2,'maximize');
    await press(2,'unmaximize');
    await press(1,'minimize');
  }
  await press(0,'close');
  dispose();
  check(header.children.length === 1 && header.firstElementChild === rail, 'release');
  fixture.report({checks});
}
test().catch(e => fixture.report({error:e.stack}));
