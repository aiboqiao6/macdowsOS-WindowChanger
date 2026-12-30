// The host binds activation once. The stylesheet never handles commands.
import {bindCaptionActivation} from './caption-activation.mjs';
const unbind = bindCaptionActivation();
const {core, event, window:api}=window.__TAURI__;
const win=api.getCurrentWindow(), child=win.label==='dialog';
const slot=document.querySelector('#slot');
const check=(ok,msg)=>{if(!ok)throw Error(msg)};
const css=document.createElement('style');
document.head.append(css);
document.documentElement.setAttribute('data-css-injection-root','true');
const [close,min,max,restore]=Array.from(themeCSS.matchAll(/path\[d="([^"]+)"\]/g),x=>x[1]);
let pending, calls=0;
function mount(){
  const row=document.createElement(child?'header':'div');
  row.style.cssText='box-sizing:border-box;display:flex;justify-content:flex-end;width:100%;height:36px;padding:10px';
  const drag=document.createElement('div');
  drag.dataset.tauriDragRegion='true';
  drag.style.flex='auto';
  const group=document.createElement('div');
  group.style.cssText='display:flex;align-items:center;gap:8px';
  row.append(drag,group);
  for(const glyph of child?[close]:[min,max,close]){
    const key=document.createElement('button');
    key.className='MuiIconButton-root';
    key.style.cssText='display:inline-flex;justify-content:center;align-items:center;padding:5px';
    key.innerHTML='<svg class="MuiSvgIcon-root"><path d="'+glyph+'"/></svg>';
    key.onclick=()=>{
      calls++;
      if(child)pending=win.close();
      else if(glyph===min)pending=win.minimize();
      else if(glyph===max)pending=win.toggleMaximize();
    };
    group.append(key);
  }
  slot.replaceChildren(row);
  return {drag,group,keys:[...group.children]};
}
function verify({drag,group,keys}){
  const sorted=[keys.at(-1),...keys.slice(0,-1)];
  for(const [i,key] of sorted.entries()){
    const lamp=getComputedStyle(key,'::before');
    check(lamp.width==='12px' && lamp.height==='12px' && lamp.borderRadius==='50%','circle');
    check(lamp.backgroundColor===(document.hasFocus()?['rgb(255, 95, 87)','rgb(255, 189, 46)','rgb(40, 200, 64)'][i]:'rgb(181, 181, 181)'),'role');
    check(key.offsetLeft===8+20*i && key.offsetWidth===20 && !key.firstChild.checkVisibility(),'left slots');
  }
  check(drag.offsetWidth>0 && group.offsetLeft===0,'drag retained');
}
async function run(){
  css.textContent='@scope ([data-css-injection-root]) to (.monaco-editor) {'+themeCSS+'}';
  let state=mount();
  verify(state);
  await win.show();
  if(child){state.keys[0].click();await pending;return}
  const [yellow,green,red]=state.keys;
  yellow.click();await pending;check(await win.isMinimized(),'minimize');
  await win.unminimize();
  for(const expected of [true,false]){
    green.click();await pending;
    check(await win.isMaximized()===expected,'toggle');
    green.querySelector('path').setAttribute('d',expected?restore:max);
    verify(state);
  }
  red.click();check(calls===4,'original close veto');
  for(const [target,key,value] of [[red,'aria-pressed','false'],[yellow,'type','submit'],
    [green,'aria-controls','pane'],[state.group,'role','toolbar']]){
    target.setAttribute(key,value);
    check(red.firstChild.checkVisibility(),'excluded '+key);
    target.removeAttribute(key);
    verify(state);
  }
  const rip=document.createElement('span');
  rip.className='MuiTouchRipple-root';
  red.append(rip);verify(state);
  rip.className='badge';
  check(red.firstChild.checkVisibility(),'business badge');
  rip.remove();
  yellow.remove();green.remove();
  check(red.firstChild.checkVisibility(),'ambiguous lone close');
  const dialog=document.createElement('div');
  dialog.setAttribute('role','dialog');
  const row=state.group.parentElement;
  slot.append(dialog);dialog.append(row);
  verify({...state,keys:[red]});
  slot.replaceChildren(row);
  state.group.prepend(yellow,green);verify(state);
  red.disabled=true;
  check(getComputedStyle(red,'::before').backgroundColor==='rgb(150, 150, 150)','disabled');
  state.group.prepend(document.createElement('button'));
  check(red.firstChild.checkVisibility(),'foreign command');
  state=mount();verify(state);
  state.drag.dataset.tauriDragRegion='false';
  check(state.keys[0].firstChild.checkVisibility(),'drag revoked');
  state.drag.dataset.tauriDragRegion='true';verify(state);
  let done;
  const closed=new Promise(resolve=>{done=resolve});
  await event.once('dialog-destroyed',done);
  await core.invoke('open_dialog');await closed;
  unbind();
  css.remove();
  check(state.keys.every(k=>k.firstChild.checkVisibility()),'restore CSS');
  await core.invoke('finish',{result:'PASS Tauri Material theme: before show, original commands, owner and child, refresh, exclusions and undo'});
}
run().catch(e=>core.invoke('finish',{result:'FAIL '+win.label+' '+e.message+' '+e.stack}));
