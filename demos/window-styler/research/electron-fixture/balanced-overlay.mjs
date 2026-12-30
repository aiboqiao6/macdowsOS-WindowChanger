import {installLocalOverlay} from './electron-local-overlay.mjs';

window.MutationObserver = window.ResizeObserver = class {constructor(){throw Error('Unexpected observer')}};
const header = () => document.querySelector('header');
const double = header().hasAttribute('data-double');
const spacer = document.createElement('div'), slot = document.createElement('div');
slot.setAttribute('data-tauri-decorum-tb','');
spacer.className='fixed';
if (double) {
  const css = document.createElement('style');
  css.textContent='.fixed{flex-shrink:0} nav{min-width:auto;width:100%;height:100%}';
  document.head.append(css);
}
const nav = document.querySelector('nav');
const [menu, title, tools] = nav.children;
const field = document.createElement('input');
field.value = 'unchanged';
field.style.cssText = 'width:120px;app-region:no-drag';
let invoked = 0;
menu.onclick = tools.onclick = () => ++invoked;
window.keys = () => [...(document.querySelector('window-changer-lights')?.shadowRoot.children || [])];
const view = {
  render() {
    const next = header().cloneNode(false);
    nav.style.gridTemplateColumns = 'minmax(0,1fr) auto minmax(0,1fr)';
    nav.replaceChildren(...[menu,field,tools].map((node,i) => {
      const cell = document.createElement('div');
      cell.style.cssText = 'display:flex;align-items:center;min-width:0';
      cell.append(node);
      if (i===1) cell.prepend(title);
      return cell;
    }));
    if (double) {
      nav.lastElementChild.setAttribute('data-tauri-drag-region','');
      nav.lastElementChild.append(spacer,slot);
      next.style.width=next.style.maxWidth='env(titlebar-area-width, calc(100vw - 138px))';
      spacer.style.width='138px';
    }
    next.append(nav);
    header().replaceWith(next);
    this.layout('ltr',false);
  },
  layout(dir,reverse,factor=1) {
    if (double) {
      nav.style.zoom=String(1/Math.min(factor,1));
      const reserve=138/Math.max(factor,1)+'px';
      spacer.style.width=reserve;
      header().style.width=header().style.maxWidth='env(titlebar-area-width, calc(100vw - '+reserve+'))';
    }
    document.documentElement.dir = dir;
    for (const [i,cell] of [...nav.children].entries()) {
      cell.style.flexDirection = reverse ? 'row-reverse' : 'row';
      cell.style.justifyContent = i===1 ? 'center' : (i===0)!==reverse ? 'flex-start' : 'flex-end';
    }
  },
  applyTheme(name,value) {nav.style.setProperty(name,value);}
};
const original = view.render;
const sheets = document.adoptedStyleSheets.length;
window.start = async () => {
  view.render();
  window.titleSession = await installLocalOverlay(view,header);
  if (!titleSession.ready() || navigator.windowControlsOverlay?.visible) throw Error('Missing initial lights');
  return keys().length;
};
window.swap = () => {
  const old = keys()[0], prev = old.getRootNode().host.parentNode;
  view.render();
  old.click();
  return titleSession.ready() && keys()[0] !== old && !prev.querySelector('window-changer-lights');
};
window.sample = (dir,reverse,factor) => {
  field.focus();
  field.setSelectionRange(2,5);
  view.layout(dir,reverse,factor);
  if(double && (getComputedStyle(spacer).display!=='none' || header().clientWidth!==document.documentElement.clientWidth))
    throw Error('Unreleased control space');
  const key=keys()[0], host=key.getRootNode().host;
  const count=invoked;
  menu.click();
  titleSession.refresh();
  const mid=nav.children[1].getBoundingClientRect();
  const bounds=[host,menu,nav.children[1],tools].map(x=>x.getBoundingClientRect()).sort((a,b)=>a.left-b.left);
  return {ready:titleSession.ready(),count:keys().length,stable:key===keys()[0],command:invoked===count+1,
    focus:document.activeElement===field && field.selectionStart===2 && field.selectionEnd===5,
    left:key.getBoundingClientRect().left,shift:(mid.left+mid.right-nav.getBoundingClientRect().width)/2,
    width:key.getBoundingClientRect().width,dot:parseFloat(getComputedStyle(key,'::before').width)*host.currentCSSZoom,
    separate:bounds.every((r,i)=>!i || r.left>=bounds[i-1].right-0.02)};
};
window.verifySpace = () => {
  const key=keys()[0];
  view.layout('ltr',false);
  nav.style.minWidth='0';
  spacer.style.width='98px';
  titleSession.refresh();
  if (getComputedStyle(spacer).display==='none') return false;
  header().style.width=header().style.maxWidth='env(titlebar-area-width, calc(100vw - 98px))';
  titleSession.refresh();
  if (getComputedStyle(spacer).display!=='none') return false;
  spacer.textContent='Tools';
  titleSession.refresh();
  if (getComputedStyle(spacer).display==='none') return false;
  spacer.replaceChildren();
  nav.style.removeProperty('min-width');
  titleSession.refresh();
  return keys()[0]===key && getComputedStyle(spacer).display==='none';
};
window.narrow = () => {
  const old = keys()[0];
  view.applyTheme('max-width','405px');
  const host=old.getRootNode().host;
  const ok=old===keys()[0] && host.getBoundingClientRect().right <= menu.getBoundingClientRect().left &&
    menu.getBoundingClientRect().right <= nav.children[1].getBoundingClientRect().left &&
    nav.scrollWidth<=nav.clientWidth;
  view.applyTheme('max-width','none');
  const previous=host.parentNode;
  const replacement=previous.cloneNode(false);
  replacement.append(menu);
  previous.replaceWith(replacement);
  titleSession.refresh();
  old.click();
  return ok && titleSession.ready() && keys()[0]!==old && !previous.childElementCount;
};
window.refuse = () => {
  const old=keys()[0];
  view.applyTheme('grid-auto-flow','column');
  old.click();
  if (titleSession.ready() || keys().length) throw Error('Unexpected grid retained');
  view.applyTheme('grid-auto-flow','row');
  return titleSession.ready();
};
window.detach = () => {
  titleSession.dispose();
  return (!double || getComputedStyle(spacer).display!=='none' && spacer.style.width==='138px') && !keys().length && view.render===original && nav.children.length===3 && field.isConnected && sheets===document.adoptedStyleSheets.length;
};
