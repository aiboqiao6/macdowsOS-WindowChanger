import {installLocalOverlay} from './electron-local-overlay.mjs';

window.MutationObserver=window.ResizeObserver=class {constructor(){throw Error('Unexpected observer')}};
const header=()=>document.querySelector('header');
const rail=document.querySelector('nav');
const [menu,tabs,tools]=rail.children;
const gap=document.createElement('div');
gap.style.flex='1';
const sheets=document.adoptedStyleSheets.length;
const css=document.createElement('style');
css.textContent=`
 header {background:#24282f;color:#eee;font:13px "Segoe UI"}
 nav {display:flex;box-sizing:border-box;height:100%;overflow:hidden;min-width:auto;gap:6px;padding:0 12px}
 button {color:inherit;font:inherit;background:none;border:0;border-radius:5px;padding:4px 8px;flex:none}
 span {display:flex;overflow:auto;scrollbar-width:none;gap:4px;app-region:no-drag}
 span button {background:#393e47}
 span button:focus {outline:1px solid #82b3f7;outline-offset:-2px}
`;
document.head.append(css);
rail.insertBefore(gap,tools);
tabs.replaceChildren();
let clicks=0;
tabs.onclick=()=>++clicks;
window.keys=()=>[...(document.querySelector('window-changer-lights')?.shadowRoot.children||[])];
const view={
  render(){
    const copy=header().cloneNode(false);
    copy.style.width=copy.style.maxWidth='env(titlebar-area-width, calc(100vw - 138px))';
    copy.append(rail);
    header().replaceWith(copy);
    this.layout('ltr',false,2);
  },
  layout(dir,reverse,count){
    header().dir=dir;
    header().style.flexDirection=reverse?'row-reverse':'row';
    while(tabs.children.length>count) tabs.lastElementChild.remove();
    while(tabs.children.length<count) {
      const tab=document.createElement('button');
      tab.textContent='Document '+(tabs.children.length+1);
      tabs.append(tab);
    }
  },
  refresh(next){header().replaceChildren(next);},
  applyTheme(name,value){rail.style.setProperty(name,value);}
};
const original=view.render;
window.start=async()=>{
  view.render();
  window.titleSession=await installLocalOverlay(view,header);
  if(!titleSession.ready() || navigator.windowControlsOverlay?.visible) throw Error('Missing tab lights');
  return keys().length;
};
window.swap=()=>{
  const old=keys()[0],parent=header();
  view.render();
  old.click();
  return titleSession.ready() && keys()[0]!==old && !parent.querySelector('window-changer-lights');
};
window.sample=(dir,reverse,count)=>{
  const key=keys()[0],tab=tabs.firstElementChild,before=clicks;
  tab.focus();
  view.layout(dir,reverse,count);
  tab.click();
  tabs.lastElementChild.scrollIntoView({inline:'nearest',block:'nearest'});
  const visible=node=>{
    const r=node.getBoundingClientRect(), clip=tabs.getBoundingClientRect();
    return r.left>=clip.left-1 && r.right<=clip.right+1;
  };
  const overflow=tabs.scrollWidth>tabs.clientWidth && tabs.scrollLeft!==0;
  const last=visible(tabs.lastElementChild);
  tab.scrollIntoView({inline:'nearest',block:'nearest'});
  const host=key.getRootNode().host, rect=key.getBoundingClientRect();
  return {ready:titleSession.ready(),count:keys().length,focus:document.activeElement===tab,
    command:clicks===before+1,stable:keys()[0]===key,left:rect.left,width:rect.width,
    dot:parseFloat(getComputedStyle(key,'::before').width)*host.currentCSSZoom,
    separate:host.getBoundingClientRect().right<=rail.getBoundingClientRect().left+0.01 &&
      rail.clientWidth>=rail.scrollWidth,filled:header().clientWidth===document.documentElement.clientWidth,
    overflow,ends:last && visible(tab)};
};
window.switchRail=()=>{
  const grid=document.createElement('div');
  grid.style.cssText='display:grid;flex:1;min-width:0;grid-template-columns:minmax(0,1fr) auto minmax(0,1fr)';
  for(let i=0;i<3;i++){
    const cell=document.createElement('div');
    cell.style.cssText='display:flex;min-width:0;align-items:center';
    if(i===1) cell.textContent='Overview';
    grid.append(cell);
  }
  const old=keys()[0],size=keys().length;
  view.refresh(grid);
  old.click();
  if(!titleSession.ready() || keys().length!==size || !grid.querySelector('window-changer-lights')) return false;
  const middle=keys()[0];
  view.refresh(rail);
  middle.click();
  return titleSession.ready() && keys().length===size && !grid.querySelector('window-changer-lights') &&
    header().querySelectorAll('window-changer-lights').length===1 && keys()[0]!==old &&
    keys()[0].getRootNode().host.parentElement===header() && document.adoptedStyleSheets.length===sheets+1;
};
window.refuse=()=>{
  for(const [name,value] of [['overflow','visible'],['flex-wrap','wrap'],['min-width','2000px'],['flex-shrink','0']]){
    const old=keys()[0];
    view.applyTheme(name,value);
    old.click();
    if(keys().length || titleSession.ready() || header().clientWidth>=document.documentElement.clientWidth) return false;
    view.applyTheme(name,'');
    if(!titleSession.ready()) return false;
  }
  tools.style.width='2000px';
  titleSession.refresh();
  if(keys().length) return false;
  tools.style.width='';
  titleSession.refresh();
  return titleSession.ready();
};
window.detach=()=>{
  titleSession.dispose();
  return !keys().length && original===view.render && sheets===document.adoptedStyleSheets.length &&
    header().style.width===header().style.maxWidth && header().clientWidth<document.documentElement.clientWidth;
};
