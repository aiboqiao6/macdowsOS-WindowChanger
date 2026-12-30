import * as React from 'react';
import {createRoot} from 'react-dom/client';
import {flushSync} from 'react-dom';
import {createReactTitleLayout} from './dom-title-layout.mjs';

const {core,window:api,event}=window.__TAURI__;
const win=api.getCurrentWindow(), child=win.label==='dialog';
const h=React.createElement, mount=document.querySelector('#slot');
mount.replaceChildren();
const root=createRoot(mount), originalShow=win.show;
const title=createReactTitleLayout(React,{win});
const check=(ok,why)=>{if(!ok)throw Error(why)};
const strip=()=>mount.querySelector('window-changer-lights');
const keys=()=>[...(strip()?.shadowRoot.children??[])];
let actions=[], operation, help=0, layouts=0;
const pending=new Promise(()=>{});
function Header({mode='fixed',rtl=false,serial,epoch=0,paused=false,muted=false}) {
  const ref=title.useTitle();
  React.useLayoutEffect(()=>{layouts++;});
  if(paused) React.use(pending);
  const fixed=mode==='fixed',grid=mode==='grid';
  const parts=child?['close']:mode==='pair'?['minimize','close']:['maximize-restore','minimize','close'];
  const drag={'data-tauri-drag-region':''};
  const actionsView=parts.map(role=>h('button',{key:role,type:'button','data-window-action':role,
    disabled:role==='minimize'&&muted, onClick:()=>{
      actions.push([serial,role]);
      if(role==='maximize-restore')operation=win.toggleMaximize();
      else if(role==='close'&&child)operation=win.close();
    }},role));
  actionsView.unshift(h('button',{key:'help',type:'button','data-window-tool':'',onClick:()=>{help++;}},'Help'));
  return h('div',{ref,key:epoch},h('header',{
    ...(fixed?drag:{}),dir:rtl?'rtl':'ltr',
    style:{WebkitAppRegion:fixed?'drag':undefined,display:grid?'grid':'flex',gridTemplateColumns:grid?'1fr max-content':undefined,
      height:36,position:'fixed',inset:'0 0 auto',boxSizing:'border-box',paddingInline:6,
      background:rtl?'#234':'#eee',justifyContent:'flex-end'}},
    fixed?null:h('div',{...drag,style:{flex:'auto',WebkitAppRegion:'drag'}},'Title'),
    h('div',{className:'controls',style:{display:'flex',WebkitAppRegion:'no-drag'}},actionsView)));
}
function tree(props,duplicate=false) {
  return h(React.StrictMode,null,h(React.Suspense,{fallback:null},
    h(Header,{...props,key:1}),duplicate?h(Header,{...props,key:2}):null));
}
function publish(props,duplicate=false) {flushSync(()=>root.render(tree(props,duplicate)));}
function verify(stage,count=3) {
  const host=strip(), buttons=keys();
  check(title.ready() && host && mount.querySelectorAll('window-changer-lights').length===1 &&
    buttons.length===(child?1:count),stage+' missing or duplicate strip '+mount.innerHTML.slice(0,550));
  check(buttons.every(b=>b.offsetWidth===20&&getComputedStyle(b,'::before').width==='12px'),stage+' geometry');
  check([...mount.querySelectorAll('[data-window-action]')].every(b=>!b.checkVisibility()),stage+' native keys');
  mount.querySelector('[data-window-tool]').click();
}
async function run(){
  let rejected=false;
  try{await win.show();}catch{rejected=true;}
  check(rejected&&!await win.isVisible(),'before React commit');
  publish({serial:1});
  verify('strict creation');
  await win.show();
  const stable=strip(), red=keys()[0];
  const editor=document.querySelector('main input');
  editor.focus();editor.setSelectionRange(1,3);
  const pointer=type=>red.dispatchEvent(new PointerEvent(type,
    {bubbles:true,composed:true,pointerType:'mouse',pointerId:1,isPrimary:true,detail:1}));
  pointer('pointerdown');
  publish({serial:2,rtl:true});
  pointer('pointerup');pointer('click');
  check(!actions.length && stable===strip() && editor.selectionStart===1 && editor.selectionEnd===3,'commit during press');
  verify('RTL update');
  React.startTransition(()=>root.render(tree({serial:3,paused:true,mode:'grid'})));
  await new Promise(resolve=>setTimeout(resolve,55));
  check(strip()===stable && title.ready(),'suspended render leaked into committed tree');
  if(!child) {
    keys()[0].click();
    check(actions.length===1 && actions[0][0]===2,'committed React handler');
  }
  publish({serial:4,mode:'pair',epoch:1});
  verify('replacement',2);
  check(!red.isConnected,'stale node');
  const before=actions.length;
  red.click();
  check(actions.length===before,'retired handler');
  publish({serial:5,mode:'grid',rtl:true,epoch:1});
  verify('same-slot grid');
  publish({serial:6,mode:'grid',epoch:1},true);
  check(!strip()&&!title.ready(),'two live title owners');
  publish({serial:7,mode:'grid',epoch:1});
  verify('unique again');
  if(child){keys()[0].click();await operation;return;}
  for(const flag of [true,false]){
    keys()[2].click();await operation;
    check(await win.isMaximized()===flag,'real React zoom');
  }
  await win.setDecorations(true);
  publish({mode:'fixed',epoch:2,serial:8});
  check(!strip()&&!title.ready()&&!mount.firstElementChild.checkVisibility(),'native frame during React update');
  await win.setDecorations(false);
  verify('back from native');
  check(help===6,'business action count');
  const last=keys()[0];
  flushSync(()=>root.render(null));
  check(!last.isConnected&&!title.ready()&&!document.adoptedStyleSheets.length,'unmount');
  publish({serial:9,mode:'flex'});
  verify('remount');
  let done;
  const closed=new Promise(resolve=>{done=resolve});
  await event.once('dialog-destroyed',done);
  await core.invoke('open_dialog');await closed;
  title.dispose();
  check(win.show===originalShow&&!strip()&&!document.adoptedStyleSheets.length,'dispose');
  root.unmount();
  await core.invoke('finish',{result:'PASS Tauri React '+React.version+' commits='+layouts+
    ' StrictMode Suspense interrupted press decoration handoff Flex Grid RTL duplicate owner remount native zoom owned dialog close'});
}
run().catch(e=>core.invoke('finish',{result:'FAIL '+win.label+' '+e.message+' '+e.stack}));
