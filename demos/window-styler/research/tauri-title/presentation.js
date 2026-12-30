import {installTitleLayout} from './dom-title-layout.mjs';

const {window:api, core, event} = window.__TAURI__;
const win = api.getCurrentWindow(), owned = win.label === 'dialog';
const slot = document.querySelector('#slot'), row = slot.firstElementChild;
const [drag, group] = row.children, [minimize, maximizeRestore, close] = group.children;
const renderer = {render(fn) { fn(); }};
const check = (ok, why) => { if (!ok) throw Error(why); };
async function run() {
  if (owned) { minimize.remove(); maximizeRestore.remove(); }
  const refs = owned ? {close} : {close,minimize,maximizeRestore};
  const original = [win.minimize,win.unminimize];
  slot.replaceChildren();
  const binding = installTitleLayout(slot,{renderer,win,resolveButtons:() => refs});
  async function blocked() {
    for (const name of ['minimize','unminimize']) {
      let reason;
      try { await win[name](); } catch (e) { reason=e.message; }
      check(reason==='Tauri drag title is not ready for '+name,'unguarded '+name);
    }
  }
  await blocked();
  check(!await win.isVisible() && !await win.isMinimized(),'early presentation');
  for (const kind of ['fixed','flex','grid']) {
    renderer.render(()=>{
      slot.replaceChildren(row);
      row.style.cssText='display:flex;justify-content:flex-end';
      group.style.cssText='display:flex;-webkit-app-region:no-drag';
      if (kind==='fixed') {
        drag.remove();
        row.setAttribute('data-tauri-drag-region','');
        row.style.cssText+=';align-items:center;-webkit-app-region:drag';
      } else {
        row.removeAttribute('data-tauri-drag-region');
        row.prepend(drag);
        drag.style.flex='auto';
        if (kind==='grid') row.style.display='grid';
      }
    });
    try { await win.show(); } catch (error) {
      throw Error(kind+' '+error.message+' '+[innerWidth,innerHeight,getComputedStyle(row).webkitAppRegion,
        getComputedStyle(group).webkitAppRegion,group.inert,row.outerHTML.slice(0,280)]);
    }
    const strip = row.querySelector('window-changer-lights');
    check(strip && group.inert,kind+' missing controls');
    if (!owned) {
      await win.minimize();
      check(await win.isMinimized(),kind+' minimize');
      await win.unminimize();
      check(!await win.isMinimized() && strip.isConnected,kind+' restore');
      if (!innerWidth || innerHeight<36)
        await new Promise(resolve=>window.addEventListener('resize',resolve,{once:true}));
    }
    renderer.render(()=>slot.replaceChildren());
    await blocked();
    check(!strip.isConnected && !group.inert,kind+' retired template');
  }
  binding.dispose();
  check(win.minimize===original[0] && win.unminimize===original[1],'restore methods');
  if (owned) return win.close();
  let done;
  const closed = new Promise(resolve=>{done=resolve;});
  await event.once('dialog-destroyed',done);
  await core.invoke('open_dialog');
  await closed;
  await core.invoke('finish',{result:'PASS Tauri presentation: fixed, flex, grid, pre-render, retired row, native minimize/restore, owned and disposal'});
}
run().catch(e=>core.invoke('finish',{result:'FAIL '+win.label+' '+e.message+' '+e.stack}));
