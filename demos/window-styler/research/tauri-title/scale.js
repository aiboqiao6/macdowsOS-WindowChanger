import {installTitleLayout} from './dom-title-layout.mjs';
const {core,event,window:api,webview:views}=window.__TAURI__;
const win=api.getCurrentWindow(), child=win.label==='dialog';
const webview=views.getCurrentWebview(), original=webview.setZoom;
const slot=document.querySelector('#slot');
const renderer={render(grid) {
  const wrap=document.createElement('header');
  wrap.style.cssText='position:fixed;inset:0 0 auto;display:flex;height:36px;justify-content:flex-end';
  if (grid) {
    wrap.style.display='grid';
    wrap.style.gridTemplateColumns='1fr max-content';
    wrap.dir='rtl';
    wrap.innerHTML='<div data-tauri-drag-region></div>';
  } else {
    wrap.setAttribute('data-tauri-drag-region','');
    wrap.style.webkitAppRegion='drag';
  }
  const group=document.createElement('div');
  group.style.cssText='display:flex;-webkit-app-region:no-drag';
  for(const action of child?['close']:['close','minimize','maximize-restore']) {
    const button=document.createElement('button');
    button.type='button';
    button.dataset.windowAction=action;
    button.textContent=action;
    group.append(button);
  }
  wrap.append(group);
  slot.replaceChildren(wrap);
}};
const check=(ok,msg)=>{if(!ok)throw Error(msg)};
async function run() {
  slot.replaceChildren();
  const scale=await win.scaleFactor();
  const title=installTitleLayout(slot,{renderer,win,webview});
  function verify(factor) {
    const host=slot.querySelector('window-changer-lights');
    const key=host?.shadowRoot.firstElementChild;
    check(title.ready() && key && !slot.querySelector('[data-window-action]').checkVisibility(),'title '+factor);
    const width=key.getBoundingClientRect().width*devicePixelRatio/scale;
    const dot=parseFloat(getComputedStyle(key,'::before').width)*parseFloat(getComputedStyle(host).zoom)*devicePixelRatio/scale;
    check(Math.abs(devicePixelRatio/scale-factor)<0.01 && Math.abs(width-20)<0.1 && Math.abs(dot-12)<0.1,
      [factor,devicePixelRatio,scale,width,dot].join('/'));
  }
  renderer.render(child);
  await Promise.all([webview.setZoom(1.25),win.show()]);
  await new Promise(resolve=>setTimeout(resolve,100));
  verify(1.25);
  renderer.render(!child);
  verify(1.25);
  await Promise.all([webview.setZoom(1.5),webview.setZoom(0.8)]);
  await new Promise(resolve=>setTimeout(resolve,100));
  verify(0.8);
  await webview.setZoom(1);
  await new Promise(resolve=>setTimeout(resolve,100));
  verify(1);
  title.dispose();
  check(webview.setZoom===original,'handback');
  const denied={setZoom:async()=>{throw Error('denied')}};
  const next=installTitleLayout(slot,{renderer,win,webview:denied});
  try {await denied.setZoom(1.2);throw Error('accepted');}catch(e){check(e.message==='denied','expected rejection');}
  check(next.ready() && getComputedStyle(slot.querySelector('window-changer-lights')).zoom==='1','rollback');
  next.dispose();
  if(child) return win.close();
  let done;
  const closed=new Promise(resolve=>{done=resolve});
  await event.once('dialog-destroyed',done);
  await core.invoke('open_dialog');
  await closed;
  await core.invoke('finish',{result:'PASS Tauri scale main + owned, hidden zoom, Flex/Grid RTL rebuild, serialized zoom, 20/12 DIP, handback, denied rollback'});
}
run().catch(e=>core.invoke('finish',{result:'FAIL '+win.label+' '+e.message+' '+e.stack}));
