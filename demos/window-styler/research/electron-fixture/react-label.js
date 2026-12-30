import * as React from 'react';
import {createRoot} from 'react-dom/client';
import {flushSync} from 'react-dom';
import {createReactLocalOverlay} from './electron-local-overlay.mjs';

const h=React.createElement, container=document.createElement('main');
const actionsPage=document.querySelector('header').hasAttribute('data-actions');
document.querySelector('header').replaceWith(container);
const root=createRoot(container);
window.MutationObserver=window.ResizeObserver=class {constructor(){throw Error('Unexpected observer')}};
const sheetCount=document.adoptedStyleSheets.length;
const header=()=>container.querySelector('header');
window.keys=()=>[...(container.querySelector('window-changer-lights')?.shadowRoot.children||[])];
let actions=0, generation=0;
function Caption({mode,dir,reverse,padded,dark,fail}) {
  const ref=titleSession.useHeader();
  const tool=(name)=>h('button',{key:name,type:'button',onClick:()=>++actions,
    style:{WebkitAppRegion:fail==='hit'?'drag':'no-drag',background:'transparent',color:'inherit',
      border:'none',font:'inherit',padding:'0 6px'}},name);
  const style={display:'flex',alignItems:'center',boxSizing:'border-box',height:'36px',gap:'6px',
    paddingInline:padded?'8px':'0px',background:dark?'#25272c':'#f4f5f7',color:dark?'#f1f1f1':'#272a30',
    font:'13px "Segoe UI"',borderBottom:'1px solid rgba(128,128,128,.2)',
    WebkitAppRegion:fail==='drag'?'no-drag':'drag',flexWrap:fail==='wrap'?'wrap':'nowrap',
    flexDirection:reverse?'row-reverse':'row'};
  if (mode==='paired' || fail==='capped') {
    style.width='env(titlebar-area-width, calc(100vw - 138px))';
    style.maxWidth=fail==='capped'?'65%':style.width;
  }
  const labelStyle={flex:'1',minWidth:0,overflow:'hidden',whiteSpace:'nowrap',textOverflow:fail==='clip'?'clip':'ellipsis'};
  const noLabel=mode==='actions'||mode==='many'||mode==='single';
  return h('header',{ref,dir,style,'data-window-titlebar':actionsPage && fail!=='marker' ? 'true':undefined},
    mode==='many' && tool('History'),
    mode==='both' && tool('Back'),
    !noLabel && h(mode==='heading' || fail==='plain' ? 'div' : mode==='level' ? 'h4' : 'span',
      {key:'title',role:mode==='heading'?'heading':undefined,'aria-level':mode==='heading'?3:undefined,
       style:{...labelStyle,margin:0}},mode==='long'?'A long document name '.repeat(25):'Project overview'),
    fail==='double' && h('span',{key:'extra',style:labelStyle},'Ambiguous title'),
    mode==='single' && tool('Settings'),
    mode!=='alone' && mode!=='single' && h('div',{key:'tools',style:{display:'flex',alignItems:'center'}},
      h('input',{key:'input',defaultValue:'selection',style:{width:'90px',WebkitAppRegion:'no-drag'}}),
      tool('Pin')),
    (mode==='both'||mode==='many') && tool('More'));
}
function draw(mode='both',dir='ltr',reverse=false,padded=true,dark=false,fail='',count=1) {
  flushSync(()=>root.render(h(React.StrictMode,null,Array.from({length:count},(_,i)=>
    h(Caption,{key:generation+'-'+i,mode,dir,reverse,padded,dark,fail})))));
}
window.start=async()=>{
  window.titleSession=await createReactLocalOverlay(React);
  draw(actionsPage?'actions':'both');
  if(!titleSession.ready() || navigator.windowControlsOverlay?.visible || typeof window.require!=='undefined')
    throw Error('Missing isolated label row '+header()?.outerHTML.slice(0,650));
  return keys().length;
};
window.swap=()=>{
  const old=keys()[0],prev=header();
  ++generation;
  draw(actionsPage?'actions':'both');
  old.click();
  return titleSession.ready() && keys()[0]!==old && !prev.querySelector('window-changer-lights');
};
window.sample=(mode,dir,reverse,padded,dark)=>{
  const before=keys()[0], field=header().querySelector('input');
  field?.focus();
  field?.setSelectionRange(1,4);
  draw(mode,dir,reverse,padded,dark);
  const row=header(),key=keys()[0],label=row.querySelector('span');
  if (!key) throw Error('Lost title '+mode);
  const host=key.getRootNode().host;
  const focus=mode==='alone'||mode==='single'||!field||document.activeElement===field && field.selectionStart===1 && field.selectionEnd===4;
  const old=actions;
  row.querySelector('button')?.click();
  const parts=[...row.children].map(x=>x.getBoundingClientRect()).sort((a,b)=>a.left-b.left);
  return {ready:titleSession.ready(),count:keys().length,stable:before===key,focus,
    action:actions===old+(mode==='alone'?0:1),left:key.getBoundingClientRect().left,
    padding:parseFloat(getComputedStyle(row).paddingLeft),width:key.getBoundingClientRect().width,
    dot:parseFloat(getComputedStyle(key,'::before').width)*parseFloat(getComputedStyle(host).zoom),
    truncate:mode!=='long'||label.scrollWidth>label.clientWidth,
    full:row.clientWidth===document.documentElement.clientWidth &&
      (mode!=='paired'||row.style.width===row.style.maxWidth&&row.style.width.startsWith('env(')),
    separate:parts.every((r,i)=>!i||r.left>=parts[i-1].right-0.02)&&parts.at(-1).right<=row.clientWidth+0.5};
};
window.refuse=()=>{
  if(actionsPage){
    const lamp=keys()[0];
    lamp.focus();
    for(const mode of ['single','actions','both','many']){
      draw(mode);
      if(keys()[0]!==lamp || lamp.getRootNode().activeElement!==lamp)return false;
    }
    draw('single','ltr',false,true,false,'marker');
    if(keys().length||titleSession.ready())return false;
    draw('single');
    if(!titleSession.ready())return false;
    for(const fail of ['drag','marker','hit','wrap']){
      draw('many','ltr',false,true,false,fail);
      if(keys().length||titleSession.ready())throw Error('Retained actions '+fail);
      draw('actions');
      if(!titleSession.ready())return false;
    }
  }
  draw('paired');
  const target=header(),oldWidth=target.style.width;
  if (!titleSession.ready()||!oldWidth) return false;
  target.style.setProperty('max-width',oldWidth,'important');
  titleSession.refresh();
  if(keys().length||titleSession.ready()||target.style.getPropertyPriority('max-width')!=='important')return false;
  target.style.setProperty('max-width',oldWidth);
  titleSession.refresh();
  if(!titleSession.ready())return false;
  // Removing both constraints must not leave a paired CSS rule behind.
  draw();
  draw('both','ltr',false,true,false,'capped');
  if(keys().length || target.style.maxWidth!=='65%')return false;
  draw();
  const lamp=keys()[0];
  lamp.focus();
  draw('alone');
  if(keys()[0]!==lamp || lamp.getRootNode().activeElement!==lamp)return false;
  draw();
  if(keys()[0]!==lamp || lamp.getRootNode().activeElement!==lamp)return false;
  for(const fail of ['capped','drag','hit','wrap','clip','plain','double','duplicate']){
    const old=keys()[0];
    draw('both','ltr',false,true,false,fail,fail==='duplicate'?2:1);
    old.click();
    if(titleSession.ready()||keys().length) throw Error('Retained '+fail);
    draw();
    if(!titleSession.ready()) throw Error('Not restored '+fail);
  }
  return true;
};
window.detach=()=>{
  const row=header(),style=row.style.cssText,children=[...row.children].filter(x=>x.localName!=='window-changer-lights');
  titleSession.dispose();
  const ok=!keys().length&&row.style.cssText===style&&children.every((x,i)=>row.children[i]===x)&&
    document.adoptedStyleSheets.length===sheetCount;
  root.unmount();
  return ok;
};
