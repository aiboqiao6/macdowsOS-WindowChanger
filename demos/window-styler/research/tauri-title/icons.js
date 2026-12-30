import {installTitleLayout} from './dom-title-layout.mjs';
const {window:api, core, event} = window.__TAURI__;
const win=api.getCurrentWindow(), child=win.label==='dialog';
const slot=document.querySelector('#slot');
slot.replaceChildren();
const renderer={render(write){write();}};
const strip=()=>slot.querySelector('window-changer-lights');
const keys=()=>[...(strip()?.shadowRoot.children??[])];
const check=(ok,reason)=>{if(!ok) throw Error(reason)};
let calls=0,tools=0,operation,bar,close;
function build(mode, count, explicit) {
  const row=document.createElement('header');
  row.style.cssText='position:fixed;inset:0 0 auto;display:flex;height:36px;box-sizing:border-box;justify-content:flex-end';
  if(mode==='whole'){
    row.setAttribute('data-tauri-drag-region','');
    row.style.webkitAppRegion='drag';
  } else {
    const drag=document.createElement('div');
    drag.setAttribute('data-tauri-drag-region','');
    drag.style.flex='auto';
    row.append(drag);
    if(mode==='grid'){
      row.style.display='grid';
      row.style.gridTemplateColumns='1fr max-content';
      row.dir='rtl';
    }
  }
  bar=document.createElement('div');
  bar.style.cssText='display:flex;-webkit-app-region:no-drag';
  row.append(bar);
  function icon(tag,action) {
    const key=document.createElement(tag);
    if(explicit) key.dataset.windowAction=action;
    key.setAttribute('role','button');
    key.tabIndex=0;
    key.innerHTML='<svg><path d="M0 0L6 6"/></svg>';
    key.onclick=()=>{
      ++calls;
      if(action==='maximize-restore')operation=win.toggleMaximize();
      if(child && action==='close')operation=win.close();
    };
    bar.append(key);
    return key;
  }
  const zoom=count===3?icon('span','maximize-restore'):null;
  const help=document.createElement('button');
  help.textContent='Help'; help.type='button'; help.dataset.windowTool='';
  help.onclick=()=>++tools;
  bar.append(help);
  close=icon('div','close');
  const min=count>=2?icon('span','minimize'):null;
  slot.replaceChildren(row);
  return {close,minimize:min,maximizeRestore:zoom,tools:[help]};
}
function verify(title,n){
  check(title.ready() && keys().length===n && !close.checkVisibility() && close.inert,'lamp count '+n);
  check(keys().every(k=>k.offsetWidth===20 && getComputedStyle(k,'::before').width==='12px'),'size');
  bar.querySelector('button').click();
}
async function run(){
  const n=child?1:3;
  let title=installTitleLayout(slot,{renderer,win});
  renderer.render(()=>build('whole',n,true));
  verify(title,n);
  await win.show();
  const old=keys()[0];
  renderer.render(()=>close.setAttribute('aria-disabled','true'));
  keys()[0].click();check(!calls&&keys()[0].disabled,'disabled');
  renderer.render(()=>build('grid',child?1:2,true));
  verify(title,child?1:2);
  old.click();check(!calls,'retired command');
  for(const change of [()=>close.removeAttribute('data-window-action'),
      ()=>close.append(document.createElement('input')),()=>close.setAttribute('aria-haspopup','menu'),
      ()=>close.setAttribute('role','tab'),()=>close.querySelector('svg').setAttribute('tabindex','0')]){
    renderer.render(()=>{build('flex',n,true); change();});
    check(!strip()&&!title.ready()&&close.checkVisibility(),'ambiguous icon');
  }
  title.dispose();
  let refs;
  title=installTitleLayout(slot,{renderer,win,resolveButtons:()=>refs});
  renderer.render(()=>{refs=build('flex',n,false)});
  verify(title,n);
  check(tools===3,'tool handoff');
  if(child){keys()[0].click();await operation;return;}
  for(const expected of [true,false]){
    keys()[2].click();await operation;
    check(await win.isMaximized()===expected,'zoom');
  }
  keys()[0].click();check(calls===3,'close veto');
  let done;
  const closed=new Promise(resolve=>{done=resolve});
  await event.once('dialog-destroyed',done);
  await core.invoke('open_dialog'); await closed;
  title.dispose();
  check(!strip()&&close.checkVisibility()&&!close.inert&&close.tabIndex===0,'restore');
  await core.invoke('finish',{result:'PASS Tauri icon commands main + owned, declared and references, flex/grid/RTL, permissions, remount, tool, 5 exclusions, zoom and close'});
}
run().catch(e=>core.invoke('finish',{result:'FAIL '+win.label+' '+e.message+' '+e.stack}));
