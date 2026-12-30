import * as React from 'react';
import {createRoot} from 'react-dom/client';
import {flushSync} from 'react-dom';
import {createReactLocalOverlay} from './electron-local-overlay.mjs';

const h = React.createElement;
const host = document.createElement('div');
document.querySelector('header').replaceWith(host);
const root = createRoot(host);
let clicks = 0;
function Caption({theme}) {
  const ref = titleSession.useHeader();
  return h('header',{ref,key:theme,dir:theme?'rtl':'ltr'},
    h('nav',null,h('button',{onClick:()=>++clicks},'Menu'),h('span',null,'Document'),h('button',null,'Tools')));
}
function draw(theme, count=1) {
  flushSync(()=>root.render(h(React.StrictMode,null,
    Array.from({length:count},(_,i)=>h(Caption,{theme,key:i})))));
}
window.keys = () => [...(document.querySelector('window-changer-lights')?.shadowRoot.children || [])];
window.start = async () => {
  window.titleSession = await createReactLocalOverlay(React);
  draw(false);
  if (!titleSession.ready() || navigator.windowControlsOverlay?.visible || typeof window.require !== 'undefined')
    throw Error('Expected isolated title');
  return keys().length;
};
window.swap = () => {
  const old = keys()[0], count = keys().length;
  draw(true);
  old.click();
  if (keys()[0] === old || keys().length !== count) throw Error('Theme replacement');
  draw(true,2);
  if (titleSession.ready() || keys().length) throw Error('Duplicate title');
  draw(false,0);
  if (titleSession.ready()) throw Error('Unmount');
  draw(true);
  document.querySelector('nav button').click();
  return clicks === 1 && titleSession.ready() && keys().length === count;
};


