// Development copy only. A swatch in the empty editor area tags each
// compositor frame independently of the title and the IPC delivery order.
import {installWorkbenchTitleLayout,installAuxiliaryWorkbenchTitleLayout} from './dom-title-layout.js';
const log = data => console.log('TitleCheck '+JSON.stringify(data));
const check = (ok, what) => { if (!ok) throw Error(what); };
export async function traceTitle(group,binding,childSlot,ownerReady = () => true) {
  const doc = group.ownerDocument, view = doc.defaultView;
  const frame = () => new Promise(done => view.requestAnimationFrame(done));
  const getComputedStyle = view.getComputedStyle.bind(view);
  const row = group.closest('.titlebar-container');
  const slot = childSlot || row.closest('.split-view-view');
  const menu = row.querySelector(':scope > .titlebar-left');
  const lamp = () => row.querySelector('window-changer-lights');
  await frame();
  const first = lamp();
  check(first && group.inert && !group.offsetWidth, 'first title');
  await doc.fonts.ready;
  await new Promise(done => setTimeout(done, 550));
  const mark = document.createElement('div');
  mark.setAttribute('aria-hidden','true');
  mark.style.cssText = 'position:fixed;inset:auto 45% 0;height:8%;z-index:2147483647;pointer-events:none';
  doc.body.append(mark);
  // A background alone never forces the original group to be visible.
  const probe = new view.CSSStyleSheet(), skin = new view.CSSStyleSheet();
  probe.replaceSync('.part.titlebar .window-controls-container {background-color:rgb(235,17,209)!important}');
  doc.adoptedStyleSheets.push(probe, skin);
  log({trace:true, auxiliary:!!childSlot, width:view.innerWidth, height:view.innerHeight, title:row.clientHeight});
  const phases = [];
  async function stage(name, change, expected, original = false) {
    const phase = phases.push(name);
    await frame();
    change();
    // Only this bounded test changes the swatch. No production frame loop.
    for (let tick = 1; tick <= 10; ++tick) {
      mark.style.backgroundColor = 'rgb('+(phase*20)+','+(tick*20)+',207)';
      await frame();
    }
    const host = lamp(), box = host?.getBoundingClientRect();
    const keys = host?.shadowRoot.querySelectorAll('button');
    const hit = key => {
      const rect = key.getBoundingClientRect();
      return doc.elementFromPoint(rect.left+rect.width/2,rect.top+rect.height/2) === host;
    };
    log({phase,name,validChange:!!expected() && ownerReady(),left:box?.left,top:box?.top,
      originalWidth:group.offsetWidth,inert:group.inert,buttons:keys?.length ?? 0,
      hits:keys ? [...keys].filter(hit).length : 0,original});
  }
  const menuRule = '.titlebar-container > .titlebar-left {order:-7!important}';
  const before = '.titlebar-container::before {content:"";flex:none;width:13px;order:-12}';
  const after = '.titlebar-container::after {content:"";flex:none;width:17px;order:14}';
  await stage('mounted', () => {}, () => lamp() === first);
  if (childSlot) {
    await stage('compact', () => row.querySelector('.codicon-screen-full').click(),
      () => row.querySelector('.codicon-screen-normal')?.checkVisibility() && lamp() === first);
  } else {
    await stage('menu-sheet', () => skin.replaceSync(menuRule),
      () => getComputedStyle(menu).order === '-7' && lamp() === first);
  }
  await stage('lead-sheet', () => skin.replaceSync(menuRule + before),
    () => getComputedStyle(row,'::before').order === '-12' && lamp() === first);
  await stage('mirror', () => { row.dir = 'rtl'; },
    () => getComputedStyle(row).direction === 'rtl' && lamp() === first);
  await stage('mirror-sheet', () => skin.replaceSync(menuRule + before + after),
    () => getComputedStyle(row,'::after').order === '14' && lamp() === first);
  await stage('ordinary', () => { skin.replaceSync(''); row.removeAttribute('dir'); },
    () => getComputedStyle(row).direction === 'ltr' && lamp() === first);
  if (childSlot) {
    await stage('expanded', () => row.querySelector('.codicon-screen-normal').click(),
      () => row.querySelector('.codicon-screen-full')?.checkVisibility() && lamp() === first);
  } else {
    await stage('split-rebuild', () => {
      const parent = slot.parentNode, next = slot.nextSibling;
      slot.remove();
      queueMicrotask(() => parent.insertBefore(slot,next));
    }, () => lamp() && lamp() !== first);
  }
  await stage('restored', () => binding.dispose(),
    () => !lamp() && group.checkVisibility() && !group.inert, true);
  let rebound;
  await stage('rebound', () => {
    rebound = childSlot ? installAuxiliaryWorkbenchTitleLayout(slot) : installWorkbenchTitleLayout();
  }, () => !!lamp() && lamp() !== first);
  // Leave the final marker intact until the subscriber has drained.
  await new Promise(done => setTimeout(done, 250));
  log({traceEnd:true,phases});
  return rebound;
}
