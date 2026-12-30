import {installLocalOverlay} from './electron-local-overlay.mjs';
window.MutationObserver=window.ResizeObserver=class {constructor(){throw Error('Unexpected observer')}};
const header=()=>document.querySelector('header');
const mid=document.querySelector('nav');
const [menu,title,tools]=mid.children;
const field=document.createElement('input');
field.value='Workspace';
mid.replaceChildren(title,field);
const div=()=>document.createElement('div');
function empty(){
  const node=div();
  node.setAttribute('aria-hidden','true');
  return node;
}
function edge(button){
  const grid=div(),box=div();
  grid.className='edge';
  box.append(button);
  grid.append(empty(),box);
  return grid;
}
let left=edge(menu),calls=0;
const right=edge(tools),line=empty(),space=empty();
line.className='line';
space.className='space';
menu.onclick=tools.onclick=()=>++calls;
const css=document.createElement('style');
css.textContent=`
 header{pointer-events:none;position:fixed;inset:0 0 auto;align-items:center;overflow-x:clip;
   background:#24272e;color:white;font:13px "Segoe UI";gap:6px}
 header::after,.line{content:"";position:absolute;pointer-events:none;inset:auto 0 0;border-bottom:1px solid #565a62}
 .space{width:32px;flex:none;height:100%;border-right:1px solid #444}
 .edge{position:relative;display:grid;grid-template-columns:max-content minmax(0,auto);min-width:max-content}
 .edge:last-of-type{margin-inline-start:auto}
 .edge>*{grid-row:1;grid-column:1/-1}
 .edge>:first-child{grid-column:1}
 nav{position:relative;display:flex;align-items:center;gap:10px;overflow-x:clip}
 input,button{pointer-events:auto;app-region:no-drag;font:inherit;color:inherit;background:#383c45;border:0;
  padding:4px 10px;border-radius:5px}
 input{outline-offset:-2px}
`;
document.head.append(css);
window.keys=()=>[...(document.querySelector('window-changer-lights')?.shadowRoot.children||[])];
const view={
  render(){
    const next=header().cloneNode(false);
    next.append(line,left,mid,right);
    header().replaceWith(next);
    this.layout('ltr',false,0);
  },
  layout(dir,reverse,size){
    header().dir=dir;
    header().style.flexDirection=reverse?'row-reverse':'row';
    if(size){space.style.width=size+'px';left.after(space);}else space.remove();
  },
  applyTheme(name,value){mid.style.setProperty(name,value);}
};
const original=view.render;
window.start=async()=>{
  view.render();
  window.titleSession=await installLocalOverlay(view,header);
  if(!titleSession.ready())throw Error('Missing shell '+JSON.stringify([header(),...header().children].map(n=>{
    const c=getComputedStyle(n);return [c.display,c.left,c.right,c.pointerEvents,c.webkitAppRegion,c.position,c.minWidth,n.scrollWidth,n.clientWidth];
  })));
  return keys().length;
};
window.swap=()=>{
  const old=keys()[0],prev=header();
  view.render();
  old.click();
  return titleSession.ready() && keys()[0]!==old && !prev.querySelector('window-changer-lights');
};
function target(node,root=document){
  const r=node.getBoundingClientRect();
  return root.elementFromPoint(r.left+r.width/2,r.top+r.height/2)===node;
}
window.sample=(dir,reverse,size)=>{
  const key=keys()[0],host=key.getRootNode().host,before=calls;
  field.focus();field.setSelectionRange(1,5);
  view.layout(dir,reverse,size);
  menu.click();tools.click();
  const bounds=[host,left,mid,right].map(x=>x.getBoundingClientRect()).sort((a,b)=>a.left-b.left);
  return {ready:titleSession.ready(),stable:key===keys()[0],count:keys().length,
    hit:keys().every(k=>target(k,host.shadowRoot))&&target(menu)&&target(tools)&&target(field),
    focus:document.activeElement===field&&field.selectionStart===1&&field.selectionEnd===5,
    command:calls===before+2,left:key.getBoundingClientRect().left,width:key.getBoundingClientRect().width,
    dot:parseFloat(getComputedStyle(key,'::before').width)*host.currentCSSZoom,
    separate:bounds.every((r,i)=>!i||r.left>=bounds[i-1].right-0.03),
    filled:header().clientWidth===document.documentElement.clientWidth};
};
window.replaceEdge=()=>{
  const old=keys()[0],next=edge(menu);
  left.replaceWith(next);left=next;
  titleSession.refresh();old.click();
  return titleSession.ready() && old!==keys()[0] && target(menu);
};
window.refuse=()=>{
  const old=keys()[0];
  line.append(document.createElement('button'));
  titleSession.refresh();old.click();
  if(keys().length)return false;
  line.replaceChildren();titleSession.refresh();
  if(!titleSession.ready())return false;
  left.style.left='5px';
  titleSession.refresh();
  if(keys().length)return false;
  left.style.left='';
  titleSession.refresh();
  if(!titleSession.ready())return false;
  for (const [node,name,value] of [
    [left,'grid-template-columns','auto 1fr'], [left.firstElementChild,'grid-row','2'],
    [right.lastElementChild,'position','absolute'], [left,'min-width','125vw']]) {
    node.style.setProperty(name,value);
    titleSession.refresh();
    if(keys().length)return false;
    node.style.removeProperty(name);
    titleSession.refresh();
    if(!titleSession.ready())return false;
  }
  view.applyTheme('position','absolute');
  if(keys().length)return false;
  view.applyTheme('position','');
  return titleSession.ready();
};
window.detach=()=>{
  titleSession.dispose();
  return !keys().length && view.render===original && left.contains(menu) && mid.contains(field) &&
    getComputedStyle(header()).pointerEvents==='none';
};
