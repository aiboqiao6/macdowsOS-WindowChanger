import {prepareTauriTitleWindow,installTitleLayout} from './dom-title-layout.mjs';

const {window:api, core, event, webviewWindow:{WebviewWindow}} = window.__TAURI__;
const win = api.getCurrentWindow(), {label} = win;
const slot = document.querySelector('#slot');
const row = slot.firstElementChild;
const check = (ok,why) => { if (!ok) throw Error(why); };
const fail = e => core.invoke('finish',{result:'FAIL '+label+' '+e+' '+(e.stack||'')});
const once = async name => {
  let resolve;
  const promise = new Promise(done => { resolve=done; });
  await event.once(name,resolve);
  return {promise};
};
const renderer = {render(fn) { fn(); }, refresh() {
  slot.replaceChildren(row.cloneNode(true));
  wire();
}};
const keys = () => [...(slot.querySelector('window-changer-lights')?.shadowRoot.children ?? [])];
function wire() {
  slot.querySelector('#titlebar-close').onclick = () => win.close().catch(fail);
}
async function open(child) {
  const loaded = await once('title-ready-'+child);
  const closed = await once('title-destroyed-'+child);
  const options = {url:'index.html',parent:win,width:420,height:230,
    decorations:true,visible:true,minimizable:false,maximizable:child==='editor'};
  const gate = prepareTauriTitleWindow(WebviewWindow,child,options);
  const proxy = gate.win;
  await proxy.once('tauri://error',e=>fail(JSON.stringify(e.payload)));
  check(options.visible && options.decorations && options.parent===win,'options mutated');
  for (const name of ['show','minimize','unminimize','setFullscreen','setDecorations']) {
    let error;
    try { await proxy[name](true); } catch (e) { error=e.message; }
    check(error==='Tauri child title is not ready for '+name,'proxy '+name);
  }
  if (child==='sheet') await proxy.hide();
  await loaded.promise;
  check(!await proxy.isVisible() && !await proxy.isDecorated(),'visible before commit');
  check(await gate.ready() && !await gate.ready(),'duplicate release');
  if (child==='sheet') {
    check(!await proxy.isVisible(),'hide lost');
    await proxy.show();
  }
  check(await proxy.isVisible(),'hidden on release');
  await event.emit('title-shown-'+child);
  await closed.promise;
}
async function run() {
  await core.invoke('verify_creation');
  const shown = label==='main' ? null : await once('title-shown-'+label);
  slot.replaceChildren();
  const title = installTitleLayout(slot,{win,renderer});
  renderer.render(()=>{
    if(label!=='main') row.querySelector('#titlebar-minimize').remove();
    if(label==='sheet') row.querySelector('#titlebar-maximize').remove();
    slot.append(row);
    wire();
  });
  const count={main:3,editor:2,sheet:1}[label];
  check(title.ready() && keys().length===count,'before show');
  if (shown) {
    await event.emit('title-ready-'+label);
    await shown.promise;
  } else await win.show();
  check(await win.isVisible() && !await win.isDecorated(),'presentation');
  const before=keys()[0];
  renderer.refresh();
  check(!before.isConnected && title.ready() && keys().length===count &&
    keys().every(key=>key.offsetWidth===20 && getComputedStyle(key,'::before').width==='12px'),'refresh');
  if (label!=='sheet') await open(label==='main'?'editor':'sheet');
  if (label==='main') {
    title.dispose();
    await core.invoke('finish',{result:'PASS Tauri creator: JS WebviewWindow, 3 HWND owner levels, hidden before commit, opener guards, cancel auto-show, refresh, original close and destruction'});
  } else keys()[0].click();
}
run().catch(fail);
