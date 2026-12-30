import {installWorkbenchTitleLayout} from './dom-title-layout.js';
const log = data => console.log('TitleCheck '+JSON.stringify(data));
const check = (ok, name) => { if (!ok) throw Error(name); };
const frame = () => new Promise(done => requestAnimationFrame(done));
const delay = ms => new Promise(done => setTimeout(done, ms));
const reloaded = sessionStorage.getItem('title-check-reload') === '1';
const binding = installWorkbenchTitleLayout();

async function test(group) {
  const row = group.closest('.titlebar-container');
  const slot = row.closest('.split-view-view');
  const lamp = () => row.querySelector('window-changer-lights');
  const checkFrame = phase => {
    const host = lamp(), box = host?.getBoundingClientRect();
    const keys = host?.shadowRoot.querySelectorAll('button');
    log({phase,left:box?.left,top:box?.top,originalWidth:group.offsetWidth,inert:group.inert,
      direction:getComputedStyle(row).direction,lightTheme:!!document.querySelector('.monaco-workbench.vs')});
    check(host && keys?.length === 3 && Math.abs(box.left)*devicePixelRatio < 1 &&
      Math.abs(box.top)*devicePixelRatio < 1 && !group.offsetWidth && group.inert,phase);
    for (const key of keys) {
      const r = key.getBoundingClientRect();
      check(document.elementFromPoint(r.left+r.width/2,r.top+r.height/2) === host,phase+' hit');
    }
    return host;
  };
  const capture = async name => {
    // requestAnimationFrame precedes presentation. Read only a settled frame.
    await frame();
    await frame();
    await delay(200);
    log({shot:name,height:row.clientHeight});
    await delay(350);
  };
  await frame();
  const host = checkFrame(reloaded ? 'reloaded first title frame' : 'light first title frame');
  await document.fonts.ready;
  await delay(550);
  if (reloaded) {
    await capture('reload');
    binding.dispose();
    check(!lamp() && !group.inert && group.offsetWidth > 0, 'release after reload');
    log({pass:true});
    window.close();
    return;
  }
  await capture('mounted');
  const menu = row.querySelector(':scope > .titlebar-left');
  const skin = new CSSStyleSheet();
  skin.replaceSync(`
    .titlebar-container > .titlebar-left[data-priority] {order:-7 !important}
    .titlebar-container[data-mark]::before {content:"";flex:none;width:13px;order:-12}
    .titlebar-container[data-mark][dir=rtl]::after {content:"";flex:none;width:17px;order:14}
  `);
  document.adoptedStyleSheets.push(skin);
  menu.dataset.priority = '';
  await frame();
  check(getComputedStyle(menu).order === '-7' && checkFrame('menu priority') === host, 'priority menu');
  row.dataset.mark = '';
  await frame();
  check(getComputedStyle(row, '::before').order === '-12' && checkFrame('generated lead') === host, 'leading mark');
  row.dir = 'rtl';
  await frame();
  check(getComputedStyle(row, '::after').order === '14' && checkFrame('generated mirror') === host, 'mirrored mark');
  delete menu.dataset.priority;
  delete row.dataset.mark;
  document.adoptedStyleSheets = document.adoptedStyleSheets.filter(s => s !== skin);
  await frame();
  check(checkFrame('mirror') === host, 'same lights in mirror');
  await capture('mirror');
  row.removeAttribute('dir');
  await frame();
  const parent = slot.parentElement, next = slot.nextSibling;
  slot.remove();
  await Promise.resolve();
  check(!group.inert && !lamp(), 'detached controls restored');
  slot.classList.remove('split-view-view');
  parent.insertBefore(slot,next);
  await Promise.resolve();
  check(!lamp() && !group.inert, 'unidentified split left alone');
  slot.classList.add('split-view-view');
  await frame();
  const renewed = checkFrame('reinserted');
  check(renewed !== host, 'rebound after late split class');
  const duplicate = document.createElement('div');
  duplicate.hidden = true;
  document.body.append(duplicate);
  await Promise.resolve();
  const close = group.querySelector('.window-close');
  let oldCalls = 0;
  const count = e => { oldCalls++; e.stopImmediatePropagation(); };
  close.addEventListener('click', count, true);
  duplicate.className = 'monaco-workbench';
  renewed.shadowRoot.querySelector('button').click();
  close.removeEventListener('click', count, true);
  check(!oldCalls && !lamp() && !group.inert, 'ambiguous root rejects pending close');
  log({phase:'ambiguous root',oldCalls,inert:group.inert});
  duplicate.className = '';
  await frame();
  check(checkFrame('unique root') !== renewed, 'rebound after competing role removed');
  duplicate.remove();
  binding.dispose();
  check(!lamp() && !group.inert && group.offsetWidth > 0 && group.checkVisibility(), 'restored layout');
  await capture('restored');
  log({phase:'restored',originalWidth:group.offsetWidth,inert:group.inert});
  sessionStorage.setItem('title-check-reload','1');
  log({reload:true});
}

const start = new MutationObserver(() => {
  const group = document.querySelector('.part.titlebar .window-controls-container');
  if (!group?.querySelector('.window-close')) return;
  start.disconnect();
  test(group).catch(error => log({pass:false,failure:String(error)}));
});
start.observe(document.body,{childList:true,subtree:true});
