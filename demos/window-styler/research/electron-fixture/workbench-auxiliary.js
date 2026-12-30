import {installWorkbenchTitleLayout, installAuxiliaryWorkbenchTitleLayout} from './dom-title-layout.js';

const log = data => console.log('TitleCheck '+JSON.stringify(data));
const fail = error => log({pass:false,failure:String(error),trace:error.stack?.split('\n').slice(0,3)});
const check = (ok, name) => { if (!ok) throw Error(name); };
const delay = ms => new Promise(done => setTimeout(done,ms));
const frame = view => new Promise(done => view.requestAnimationFrame(done));
const mainBinding = installWorkbenchTitleLayout();
const lamp = root => root.querySelector('window-changer-lights');
const mainGroup = () => document.querySelector('.part.titlebar .window-controls-container');
function until(root,predicate,name) {
  if (predicate()) return Promise.resolve();
  return new Promise((resolve,reject) => {
    const timer = setTimeout(() => { watcher.disconnect(); reject(Error('missing '+name)); },6500);
    const watcher = new MutationObserver(() => {
      if (!predicate()) return;
      clearTimeout(timer);
      watcher.disconnect();
      resolve();
    });
    watcher.observe(root,{attributes:true,childList:true,subtree:true});
  });
}

async function test(slot) {
  const doc = slot.ownerDocument, child = doc.defaultView;
  log({phase:'auxiliary container',opener:child.opener === window,classes:[...slot.classList],
    role:slot.getAttribute('role'),owned:slot instanceof HTMLElement,direct:slot.parentElement===doc.body});
  const binding = installAuxiliaryWorkbenchTitleLayout(slot);
  const parentHost = lamp(document);
  const mainHits = [], hits = [];
  mainGroup().addEventListener('click', e => mainHits.push(e.target.className), true);
  await until(slot,() => !!slot.querySelector('.part.titlebar .window-close'),'auxiliary title');
  const group = slot.querySelector('.part.titlebar .window-controls-container');
  const row = group.closest('.titlebar-container');
  const max = group.querySelector('.window-max-restore');
  group.addEventListener('click',e => hits.push(e.target === max ? 'toggle' :
    e.target.classList.contains('window-close') ? 'close' : 'unknown'),true);
  const ready = phase => {
    const host = lamp(row), pos = host?.getBoundingClientRect(), keys = host?.shadowRoot.querySelectorAll('button');
    log({phase,client:doc.documentElement.clientWidth,left:pos?.left,top:pos?.top,
      available:group.offsetWidth,inert:group.inert,count:keys?.length,mainSame:lamp(document) === parentHost});
    check(!!host && keys?.length===3 && group.inert && !group.offsetWidth,phase+' commands');
    check(Math.abs(pos.left)*child.devicePixelRatio<1 && Math.abs(pos.top)*child.devicePixelRatio<1,phase+' edge');
    for (const k of keys) {
      const r=k.getBoundingClientRect();
      check(doc.elementFromPoint(r.left+r.width/2,r.top+r.height/2) === host,phase+' hit');
    }
    check(lamp(document)===parentHost && mainGroup().inert && !mainHits.length,phase+' owner');
    return keys;
  };
  await frame(child);
  if (!lamp(slot)) {
    const tree = [];
    for(let node=group;node;node=node.parentElement) {
      const css=child.getComputedStyle(node);
      tree.push([node.className,node.clientWidth,css.display,css.position,css.flexDirection,
        css.paddingLeft,css.marginLeft,css.justifyContent,node.parentElement?.firstElementChild===node]);
    }
    log({tree,original:[...group.children].map(n=>n.className),overlay:child.navigator.windowControlsOverlay?.visible});
  }
  ready('auxiliary first title frame');
  if (new URL(import.meta.url).searchParams.has('frames')) {
    const {traceTitle} = await import('./workbench-frame-stages.js');
    await traceTitle(group,binding,slot,() => lamp(document) === parentHost &&
      mainGroup().inert && !mainHits.length && !hits.length);
    return finish('close');
  }
  await doc.fonts.ready;
  await delay(500);
  log({shot:'auxiliary',height:row.clientHeight});
  await delay(350);
  const normal = ready('auxiliary settled');
  // Only touch the isolated copy. Intercept any leak before its
  // original child or main command can change the window state.
  let attempted = 0, escaped = 0;
  const reject = e => { ++escaped; e.stopImmediatePropagation(); };
  for (const source of [mainGroup(), group]) {
    source.addEventListener('click', reject, true);
    for (const button of source.children) { ++attempted; button.click(); }
    source.removeEventListener('click', reject, true);
  }
  log({phase:'suppressed sources',attempted,escaped,childHits:hits.length,ownerHits:mainHits.length});
  check(attempted === 6 && !escaped && !hits.length && !mainHits.length, 'original commands suppressed');
  const adopted = [...normal].filter(key => key instanceof HTMLButtonElement && key.ownerDocument === doc).length;
  log({phase:'child button ownership',adopted});
  check(adopted === 3, 'buttons must use opener constructors and the child document');
  // Only the child changes its skin. Its sheet belongs to the child
  // document, while the menu and the light buttons came from the opener.
  const skin = new child.CSSStyleSheet();
  skin.replaceSync(`
    .titlebar-container[data-edge]::before {content:"";flex:none;width:15px;order:-19}
    .titlebar-container[data-edge][dir=rtl]::after {content:"";flex:none;width:18px;order:22}
  `);
  doc.adoptedStyleSheets.push(skin);
  const parentOrder = getComputedStyle(parentHost).order;
  row.dataset.edge = '';
  await frame(child);
  check(child.getComputedStyle(row, '::before').order === '-19' &&
    ready('child leading decoration')[0] === normal[0], 'child generated lead');
  row.dir = 'rtl';
  await frame(child);
  check(child.getComputedStyle(row, '::after').order === '22' &&
    ready('child mirrored decoration')[0] === normal[0], 'child generated mirror');
  row.removeAttribute('dir');
  delete row.dataset.edge;
  doc.adoptedStyleSheets = doc.adoptedStyleSheets.filter(sheet => sheet !== skin);
  await frame(child);
  check(ready('child ordinary order')[0] === normal[0] &&
    getComputedStyle(parentHost).order === parentOrder && !hits.length, 'owner order and command isolation');
  const normalWidth = doc.documentElement.clientWidth;
  const compact = row.querySelector('.codicon-screen-full');
  check(compact?.checkVisibility(), 'compact mode control');
  compact.click();
  await until(row,()=>!!row.querySelector('.codicon-screen-normal'),'compact title');
  await frame(child);
  const compactKeys = ready('compact title');
  check(compactKeys[0]===normal[0] && !hits.length,'compact mode command isolation');
  row.querySelector('.codicon-screen-normal').click();
  await until(row,()=>!!row.querySelector('.codicon-screen-full'),'ordinary title');
  await frame(child);
  check(ready('ordinary title')[0]===normal[0] && !hits.length, 'ordinary title command isolation');
  normal[2].click();
  await until(max,()=>max.classList.contains('codicon-chrome-restore'),'child maximized');
  await frame(child);
  ready('auxiliary maximized')[2].click();
  await until(max,()=>max.classList.contains('codicon-chrome-maximize'),'child restored');
  await frame(child);
  if (doc.documentElement.clientWidth !== normalWidth) await new Promise((done, reject) => {
    const size = new child.ResizeObserver(() => {
      if (doc.documentElement.clientWidth !== normalWidth) return;
      size.disconnect();
      clearTimeout(timeout);
      done();
    });
    const timeout = setTimeout(() => { size.disconnect(); reject(Error('restored viewport size')); },2500);
    size.observe(doc.documentElement);
  });
  const retired = ready('auxiliary unmaximized')[0];
  binding.dispose();
  check(!lamp(slot) && !group.inert && group.checkVisibility() && group.offsetWidth, 'child release');
  retired.click();
  check(hits.join(',')==='toggle,toggle' && !mainHits.length && lamp(document)===parentHost,'retired or parent command');
  installAuxiliaryWorkbenchTitleLayout(slot);
  return finish('toggle,toggle,close');

  async function finish(expected) {
    const unloaded = new Promise(done => child.addEventListener('pagehide',done,{once:true}));
    ready('auxiliary rebound')[0].click();
    await unloaded;
    await delay(350);
    check(hits.join(',')===expected && !mainHits.length && lamp(document)===parentHost &&
      mainGroup().inert && !lamp(slot) && !group.inert, 'independent close and cleanup');
    mainBinding.dispose();
    check(mainGroup().checkVisibility() && !mainGroup().inert && !lamp(document),'owner release');
    log({pass:true,hits,mainHits});
    window.close();
  }
}

window.addEventListener('title-fixture-created',event => test(event.detail).catch(fail),{once:true});
async function openEditor() {
  await until(document.body,()=>lamp(document) && document.querySelector('.part.editor'),'main workbench');
  await document.fonts.ready;
  await delay(1300);
  const target = document.activeElement || document.body;
  for (const type of ['keydown','keyup'])
    target.dispatchEvent(new KeyboardEvent(type,{key:'F9',code:'F9',keyCode:120,which:120,
      ctrlKey:true,altKey:true,shiftKey:true,bubbles:true,cancelable:true,view:window}));
  log({phase:'request empty editor window'});
}
openEditor().catch(fail);
