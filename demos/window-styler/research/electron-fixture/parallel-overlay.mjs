import {installLocalOverlay} from './electron-local-overlay.mjs';

window.MutationObserver = window.ResizeObserver = class {constructor(){throw Error('Unexpected observer')}};
const header = () => document.querySelector('header');
const reserved = header().hasAttribute('data-reserved');
const widthFor = n => 'env(titlebar-area-width, calc(100vw - '+n+'px))';
const named = header().hasAttribute('data-named');
const nav = document.querySelector('nav');
const [leading, title, trailing] = nav.children;
const tools = document.createElement('div'), actions = document.createElement('div');
tools.append(leading);
actions.append(trailing);
const field = document.createElement('input');
field.value = 'unchanged';
nav.append(field);
let invoked = 0;
leading.onclick = trailing.onclick = () => ++invoked;
const sheets = document.adoptedStyleSheets.length;
window.keys = () => [...(document.querySelector('window-changer-lights')?.shadowRoot.children || [])];
const view = {
  render() {
    const next = header().cloneNode(false);
    next.append(tools,nav,actions);
    header().replaceWith(next);
    this.layout(named?'named':'grid','ltr','both');
  },
  layout(mode,dir,side,explicit=false) {
    document.documentElement.dir = dir;
    const row = header();
    const parts = [side !== 'end' && tools,nav,side !== 'start' && actions].filter(Boolean);
    if (!parts.includes(tools)) tools.remove();
    else if (!tools.isConnected) row.prepend(tools);
    if (!parts.includes(actions)) actions.remove();
    else if (!actions.isConnected) nav.after(actions);
    const area = x => x===nav ? (explicit ? '搜索' : 'search') : x===tools ? 'main-menu' : 'tools';
    const visual = mode==='named' && explicit ? [...parts].reverse() : parts;
    const template = visual.map(x => x===nav?'minmax(0,1fr)':'auto').join(' ');
    row.style.cssText = 'display:'+(['grid','named'].includes(mode)?'grid':'flex')+';height:36px;gap:4px;align-items:center;'+
      'grid-template-columns:'+template+';flex-direction:'+(mode==='reverse'?'row-reverse':'row');
    if (reserved) row.style.width=widthFor(138);
    if (mode==='named') row.style.gridTemplateAreas='"'+visual.map(area).join(' ')+'"';
    for (const [i,part] of parts.entries()) {
      part.style.cssText = 'display:flex;align-items:center;flex:'+(part===nav?'1;min-width:0':'none')+
        ';grid-column:'+(explicit?i+1:'auto');
      if (mode==='named') part.style.gridArea=area(part);
    }
  },
  applyTheme(name,value) { header().style.setProperty(name,value); }
};
const original = view.render;
window.start = async () => {
  view.render();
  window.titleSession = await installLocalOverlay(view,header);
  if (!titleSession.ready() || navigator.windowControlsOverlay?.visible) throw Error('No parallel title before reveal');
  return keys().length;
};
window.swap = () => {
  const old = keys()[0], prev = header();
  view.render();
  old.click();
  return titleSession.ready() && keys()[0] !== old && !prev.isConnected &&
    !prev.querySelector('window-changer-lights') && document.adoptedStyleSheets.length===sheets+1+Number(reserved);
};
window.sample = (mode,dir,side,explicit) => {
  field.focus();
  field.setSelectionRange(2,5);
  view.layout(mode,dir,side,explicit);
  const key=keys()[0];
  if (!key) throw Error('Lost lights '+[mode,dir,side,explicit]);
  const host=key.getRootNode().host;
  const bounds=[...header().children].map(x=>x.getBoundingClientRect()).sort((a,b)=>a.left-b.left);
  if (mode==='named') {
    const expected = header().style.gridTemplateAreas.slice(1,-1).split(' ');
    const actual = [...header().children].filter(x=>x!==host).sort((a,b)=>
      a.getBoundingClientRect().left-b.getBoundingClientRect().left).map(x=>getComputedStyle(x).gridColumnStart);
    if (dir==='rtl') expected.reverse();
    if (actual.join()!==expected.join()) throw Error('Changed business order '+actual);
  }
  const count=invoked;
  const focus = document.activeElement===field && field.value==='unchanged' && field.selectionStart===2 && field.selectionEnd===5;
  (tools.isConnected?leading:trailing).click();
  const activeSheets = document.adoptedStyleSheets.length;
  titleSession.refresh();
  const dots=keys().map(k=>getComputedStyle(k,'::before').backgroundColor);
  return {ready:titleSession.ready(),windowFocused:document.hasFocus(),ratio:devicePixelRatio,left:key.getBoundingClientRect().left,
    width:key.getBoundingClientRect().width,dot:parseFloat(getComputedStyle(key,'::before').width)*parseFloat(getComputedStyle(host).zoom),
    count:keys().length,focus,command:invoked===count+1,stable:key===keys()[0],dots,
    separate:bounds.every((r,i)=>!i || r.left>=bounds[i-1].right-0.02),
    sheet:activeSheets===sheets+Number(reserved)+(mode==='grid'||mode==='named'?1:0) && activeSheets===document.adoptedStyleSheets.length};
};
window.checkWidth = () => {
  const row=header(), key=keys()[0];
  const full=()=>row.clientWidth===document.documentElement.clientWidth && titleSession.ready();
  const filled=full();
  view.applyTheme('width',widthFor(96));
  const updated=full() && row.style.width===widthFor(96) && keys()[0]===key;
  view.applyTheme('width','75%');
  key.click();
  const restored=!titleSession.ready() && !keys().length && row.style.width==='75%' &&
    !row.hasAttribute('data-window-changer-overlay-width') && document.adoptedStyleSheets.length===sheets;
  row.style.setProperty('width',widthFor(84),'important');
  titleSession.refresh();
  const priority=!titleSession.ready() && row.style.getPropertyPriority('width')==='important';
  view.applyTheme('width',widthFor(138));
  return {filled,updated,restored:restored && priority && full()};
};
window.checkAreas = () => {
  const row=header(), good=row.style.gridTemplateAreas;
  const tracks=row.style.gridTemplateColumns;
  for (const [name,value] of [['grid-template-columns',tracks],['grid-template-areas',good]]) {
    row.style.setProperty(name,value,'important');
    titleSession.refresh();
    if (keys().length || titleSession.ready()) return false;
    view.applyTheme(name,value);
    if (!titleSession.ready()) return false;
  }
  const stale=keys()[0];
  row.style.gridTemplateAreas='"tools search main-menu"';
  stale.click();
  if (!titleSession.ready() || !getComputedStyle(row).gridTemplateAreas.includes('tools search main-menu')) return false;
  view.applyTheme('grid-template-areas',good);
  for (const bad of ['"main-menu search search"', '"main-menu . tools"', '"main-menu search" "tools tools"']) {
    const old=keys()[0];
    view.applyTheme('grid-template-areas',bad);
    old.click();
    if (keys().length || titleSession.ready() || document.adoptedStyleSheets.length!==sheets) return false;
    view.applyTheme('grid-template-areas',good);
    if (!titleSession.ready()) return false;
  }
  return true;
};
window.refuse = () => {
  for (const [name,bad,good] of [['height','10px','36px'],['app-region','no-drag','drag'],
      ['grid-template-columns','1fr 1fr 1fr','auto minmax(0,1fr) auto']]) {
    const old=keys()[0];
    view.applyTheme(name,bad);
    old.click();
    if (titleSession.ready() || keys().length || document.adoptedStyleSheets.length!==sheets) throw Error(name);
    view.applyTheme(name,good);
    if (!titleSession.ready()) throw Error('Recovery '+name);
  }
  // Removing a toolbar and flipping direction can leave identical CSS text
  // for the expanded grid, even though the leading lamp column moves.
  for (const [dir,side] of [['ltr','end'],['rtl','start'],['ltr','both']]) {
    const {ready,left,width,separate}=sample('grid',dir,side,true);
    if (!ready || Math.abs(left - width * 0.4) > 0.04 || !separate) throw Error('Simultaneous direction and toolbar change');
  }
  const old=keys()[0], other=tools.cloneNode(true);
  tools.replaceWith(other);
  old.click();
  if (keys()[0]===old) throw Error('Orphan rail');
  other.replaceWith(tools);
  titleSession.refresh();
  return titleSession.ready();
};
window.detach = () => {
  const row=header(), before=row.style.cssText;
  titleSession.dispose();
  return (!reserved || row.clientWidth<document.documentElement.clientWidth && !row.hasAttribute('data-window-changer-overlay-width')) &&
    row.style.cssText===before && row.children.length===3 && row.firstElementChild===tools &&
    row.lastElementChild===actions && view.render===original && !keys().length &&
    document.adoptedStyleSheets.length===sheets && nav.contains(field);
};

window.navigation = () => {
  const row = header();
  const controls = ['Back','Forward','File','Edit','View','Help'].map(text => {
    const key = document.createElement('button');
    key.textContent = text;
    key.style.flex = 'none';
    key.onclick = () => ++invoked;
    return key;
  });
  const gap = document.createElement('div');
  gap.setAttribute('aria-hidden','true');
  gap.style.cssText = 'flex:1;min-width:0;app-region:drag';
  const search = document.createElement('input');
  search.style.cssText = 'flex:none;width:64px;app-region:no-drag';
  row.style.cssText = 'display:flex;height:36px;align-items:center;gap:2px';
  row.replaceChildren(...controls,gap,search);
  const height = row.getBoundingClientRect().height, before = search.getBoundingClientRect();
  search.value = 'keep';
  search.focus();
  search.setSelectionRange(1,3);
  const start = invoked;
  for (const dir of ['ltr','rtl']) {
    row.dir = dir;
    titleSession.refresh();
    const host = row.querySelector('window-changer-lights');
    if (!titleSession.ready() || !host || host.getBoundingClientRect().left !== 0 ||
        row.getBoundingClientRect().height !== height || search.getBoundingClientRect().width !== before.width ||
        document.activeElement !== search || search.selectionStart !== 1 || search.selectionEnd !== 3 ||
        controls.some(button => button.getBoundingClientRect().left < host.getBoundingClientRect().right))
      throw Error('Navigation layout '+dir);
    controls.forEach(button => button.click());
  }
  for (const [node,attr,value] of [[gap,'role','button'],[gap,'tabindex','0'],[controls[0],'style','flex:auto']]) {
    const saved = node.getAttribute(attr);
    node.setAttribute(attr,value);
    titleSession.refresh();
    if (titleSession.ready()) throw Error('Ambiguous title accepted: '+attr);
    if (saved === null) node.removeAttribute(attr); else node.setAttribute(attr,saved);
    titleSession.refresh();
    if (!titleSession.ready()) throw Error('No recovery');
  }
  row.removeAttribute('dir');
  view.render();
  return invoked === start + 2 * controls.length && titleSession.ready();
};
