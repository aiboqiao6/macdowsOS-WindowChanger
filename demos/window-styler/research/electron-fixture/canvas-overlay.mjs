import {installLocalCanvasOverlay} from './electron-local-overlay.mjs';

window.MutationObserver = window.ResizeObserver = class {constructor(){throw Error('Unexpected observer')}};
const header = () => document.querySelector('header');
const rail = document.querySelector('nav');
let canvas, held, exclusive = true;
window.keys = () => [...(document.querySelector('window-changer-lights')?.shadowRoot.children || [])];
const view = {
  render() {
    const slot = header().cloneNode(false);
    canvas = document.createElement('canvas');
    canvas.dataset.windowTitlebar = '';
    canvas.style.cssText='width:100%;min-width:0;height:100%';
    slot.append(canvas, rail);
    header().replaceWith(slot);
  },
  applyTheme(display,dir,height) {
    document.documentElement.dir = dir;
    header().style.cssText = 'display:'+display+';height:'+height+'px;grid-template-columns:1fr 1fr;grid-template-rows:100%';
  }
};
const original = view.render;
window.start = async () => {
  view.render();
  const title = await installLocalCanvasOverlay(view,header,{
    resolve:node => node === canvas && {exclusive, tools:rail, title:'Document',
      close:()=>{throw Error('Renderer command used')}},
    suspend(node) {
      if (held || node !== canvas) throw Error('Duplicate suspension');
      held = node;
      return () => {
        if (held !== node) throw Error('Wrong lease');
        held = null;
      };
    }
  });
  window.titleSession = title;
  if (!title.ready() || held !== canvas || canvas.isConnected || navigator.windowControlsOverlay?.visible)
    throw Error('Missing title before reveal');
  return keys().length;
};
window.swap = () => {
  const old = keys()[0];
  view.applyTheme('flex','rtl',36);
  view.render();
  old.click();
  return titleSession.ready() && document.querySelector('nav') === rail && held === canvas && keys()[0] !== old;
};
window.sample = (layout,dir,height) => {
  view.applyTheme(layout,dir,height);
  const key=keys()[0];
  if (!key) return [titleSession.ready(),canvas.isConnected,!!held];
  const host=key.getRootNode().host;
  return [titleSession.ready(),devicePixelRatio,key.getBoundingClientRect().width,
    parseFloat(getComputedStyle(key,'::before').width)*parseFloat(getComputedStyle(host).zoom),
    keys().length,held===canvas,rail.isConnected,getComputedStyle(rail).zoom];
};
window.detachCanvas = () => {
  exclusive = false;
  const old=keys()[0];
  titleSession.refresh();
  old.click();
  if (held || !canvas.isConnected || titleSession.ready()) return false;
  exclusive = true;
  titleSession.refresh();
  if (!held || !titleSession.ready()) return false;
  titleSession.dispose();
  return !held && canvas.isConnected && view.render === original && !keys().length;
};
