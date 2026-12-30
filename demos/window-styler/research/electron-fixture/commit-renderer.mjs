import {installElectronTitle} from '../../dom-title-layout.mjs';
const query=new URLSearchParams(location.search);
const kind=query.get('kind'), owned=query.get('role')==='owned';
const find=s=>document.querySelector(s);
const checks=[];
function check(state,label) {
  if(!state) throw Error(kind+': '+label);
  checks.push(label);
}
const fail=error=>fixture.report({error:error.stack || String(error)});
window.MutationObserver=window.ResizeObserver=class {
  constructor(){throw Error('unexpected title observer');}
};
const originalListen=window.addEventListener;
window.addEventListener=function(type,...args){
  if(type==='resize') throw Error('unexpected resize listener');
  return originalListen.call(this,type,...args);
};
const wrappers={reserved:'main',semantic:'main',rail:'main',header:'header',canvas:'header',index:'#slot',split:'main',
  dialog:'.td-dialog',sliding:'.video-wrap',floating:'.xmpc-player',tabs:'#slot'};
const locate=()=>find(wrappers[kind]);
const lights=()=>find('window-changer-lights');
const keys=()=>[...lights().shadowRoot.children];
let paused=false, pending, hits=0, generation=0, retired=0;
const close=()=>{ ++hits; if(kind==='header' && !owned) pending=fixture.command('close'); };
const commands={close,...(owned?{}:{minimize:()=>{pending=fixture.command('minimize');},
  maximizeRestore:()=>{pending=fixture.command('toggle');}})};
const options={
  reserved:{kind:'reserved'},
  // Both semantic layouts use default Electron discovery.
  header:{kind:'header', resolve:()=>({rail:find('nav'),overlayRemoved:true,...commands})},
  canvas:{kind:'canvas', resolve:()=>({exclusive:true,title:'File',...commands}),
    suspend:()=>{if(paused) throw Error('double canvas suspension');paused=true;
      return ()=>{paused=false;retired++;};}},
  tabs:{resolveTabTitle:()=>({tabs:find('.tab-bar'),close:find('#close'),
    minimize:find('#min'),maximizeRestore:find('#max')})},
  dialog:{resolveDialogTitle:row=>({header:row,close:row.querySelector('a'),
    heading:row.querySelector('h2'),requestClose:close})},
  split:{resolveSplitTitle:()=>({heading:find('.login-brand'),strip:find('.drag-area'),
    close:find('#close'),minimize:find('#min'),mask:find('.login-auto-login-mask')})},
  floating:{resolveFloatingTitle:row=>({group:find('.xmpc-player-operate'),heading:row.querySelector('h1'),
    close:find('#close'),minimize:find('#min'),maximizeRestore:find('#max'),
    retracted:locate().classList.contains('is-hover')})},
  sliding:{resolveSlidingTitle:()=>({group:find('.video-close'),heading:find('.video-title'),
    separator:find('.video-icon-border'),close:find('#close'),minimize:find('#min'),
    maximizeRestore:find('#max'),retracted:find('.video-look').classList.contains('video-look-hide')})}
};
const n={header:owned?1:3,canvas:1,dialog:1,split:2}[kind]??3;
const template=locate().cloneNode(true);
class Renderer {
  render(){
    const root=template.cloneNode(true);
    if(kind==='index'||kind==='tabs') root.append(find('#title').content.cloneNode(true));
    if(kind==='tabs') {
      for(const id of ['max','min','close']) {
        const key=document.createElement('div');
        key.className='win-icon-box'; key.id=id;
        key.append(document.createElement('span'));
        root.querySelector('.tab-win-icon').append(key);
      }
    }
    const button=root.querySelector('.window-close,#close');
    if(button) button.onclick=close;
    locate().replaceWith(root);
    return ++generation;
  }
  refresh(){this.render(); return generation;}
  applyTheme(dir){document.documentElement.dir=dir;}
  layout(fn){fn();}
}
const renderer=new Renderer();
let binding;
function verify(phase){
  check(binding.ready() && document.querySelectorAll('window-changer-lights').length===1 &&
    keys().length===n,phase+' count');
  const boxes=keys().map(key=>key.getBoundingClientRect());
  check(boxes.every((box,i)=>Math.abs(box.left-(locate().clientLeft+i*20))<1 &&
    box.width===20 && getComputedStyle(keys()[i],'::before').width==='12px'),phase+' edge '+boxes[0].left);
  check([...document.querySelectorAll('[data-window-changer-original]:not(window-changer-lights)')]
    .every(node=>node.inert && getComputedStyle(node).display==='none'),phase+' originals');
}
try {
  binding=installElectronTitle(renderer,locate,options[kind]);
  check(renderer.render()===1,'creation return');
  check(!navigator.windowControlsOverlay?.visible,'native overlay disabled');
  verify('commit');
  const old=keys()[0];
  check(renderer.refresh()===2,'nested commit');
  old.click();
  check(!hits,'old command released');
  verify('rebuilt');
  const red=keys()[0];
  renderer.applyTheme('rtl');
  verify('mirrored');
  renderer.applyTheme('ltr');
  verify('restored');
  if(kind!=='split') check(keys()[0]===red,'retained');
  if(kind==='sliding'||kind==='floating'){
    const target=kind==='sliding'?find('.video-look'):locate();
    const token=kind==='sliding'?'video-look-hide':'is-hover';
    renderer.layout(()=>target.classList.add(token));
    check(keys()[0].disabled,'retracted');
    renderer.layout(()=>target.classList.remove(token));
    check(!keys()[0].disabled,'expanded');
  }
  if(kind==='split'){
    const cover=document.createElement('div');
    cover.className='login-auto-login-mask';
    renderer.layout(()=>locate().append(cover));
    check(keys()[0].disabled,'masked');
    renderer.layout(()=>cover.remove());
    check(!keys()[0].disabled,'mask released');
  }
  if(kind==='rail'||kind==='semantic'||kind==='reserved'){
    const tool=find('#tool'), body=find('input'), nav=find('nav');
    let tools=0, toggles=0;
    tool.onclick=()=>tools++;
    find('#max').onclick=()=>toggles++;
    tool.firstElementChild.click();
    find('#close').click();
    find('#close i').click();
    check(!hits && tools===1 && !tool.inert && tool.getBoundingClientRect().width===32,'guard originals only');
    check([...nav.children].filter(item=>item.inert).length===3,'three suppressed');
    renderer.layout(()=>find('#max').setAttribute('aria-label','还原'));
    keys()[2].click();
    check(toggles===1 && keys()[2].title==='还原','restore by role');
    renderer.layout(()=>find('#min').setAttribute('aria-disabled','true'));
    check(keys()[1].disabled,'permission change');
    renderer.layout(()=>nav.prepend(find('#close')));
    check(keys()[0]===red && keys()[1].disabled,'order independent');
    const copy=find('#min').cloneNode(true);
    renderer.layout(()=>nav.append(copy));
    check(!lights() && !find('#close').inert && !copy.inert,'ambiguous role rolls back');
    renderer.layout(()=>copy.remove());
    verify('unique');
    if(kind==='rail'){
      renderer.layout(()=>find('aside').style.width='52px');
      check(!lights() && !find('#max').inert,'narrow rail rollback');
      renderer.layout(()=>find('aside').style.width='');
    } else {
      const min=find('#min'), max=find('#max');
      renderer.layout(()=>min.setAttribute('data-action','close'));
      check(!lights() && !min.inert,'conflicting actions release all commands');
      renderer.layout(()=>min.removeAttribute('data-action'));
      renderer.layout(()=>max.setAttribute('aria-label','撤销最大化'));
      check(keys()[2].title==='撤销最大化','legacy restore name');
      renderer.layout(()=>min.setAttribute('aria-label','Minimize to tray'));
      check(!lights() && !min.inert,'business label outranks tooltip');
      renderer.layout(()=>min.removeAttribute('aria-label'));
      check(keys()[1].title==='Minimize window','tooltip fallback');
    }
    if(kind==='reserved'){
      const back=find('#back'), title=find('h1'), row=find('header');
      let count=0;
      back.onclick=()=>count++;
      back.click();
      check(count===1 && back.getBoundingClientRect().left>=lights().getBoundingClientRect().right &&
        title.clientWidth>0 && title.scrollWidth>title.clientWidth,'fixed left slot and flexible label');
      renderer.layout(()=>back.style.marginLeft='-30px');
      check(!lights() && !find('#close').inert && find('#close').offsetWidth>0,'overlap rollback');
      renderer.layout(()=>back.style.marginLeft='');
      renderer.layout(()=>title.style.minWidth='120vw');
      check(!lights() && !find('#min').inert,'insufficient space');
      renderer.layout(()=>title.style.minWidth='');
      verify('recovered');
      renderer.layout(()=>row.style.flexWrap='wrap');
      check(!lights() && !find('#max').inert,'wrap rollback');
      renderer.layout(()=>row.style.flexWrap='');
      check(back===find('#back') && title===find('h1'),'business elements retained');
    }
    check(body===find('input') && body.value==='preserve' && tool===find('#tool'),'preserve content');
    verify('widened');
    renderer.layout(()=>find('#min').removeAttribute('aria-disabled'));
    find('#max').onclick=()=>{pending=fixture.command('toggle');};
    find('#min').onclick=()=>{pending=fixture.command('minimize');};
  }
  if(kind==='canvas')check(paused && retired===2,'canvas replaced');
  window.runTitleChecks=async()=>{
    try {
      if(kind==='rail' || kind==='semantic' || kind==='reserved' || kind==='header' && !owned && !performance.getEntriesByType('navigation').some(e=>e.type==='reload')){
        for(const [i,event] of [[2,'maximize'],[2,'unmaximize'],[1,'minimize']]){
          keys()[i].click(); check(await pending===event,event);
        }
      }
      keys()[0].click();
      if(pending) await pending;
      check(hits===1,'close routed once');
      binding.dispose();
      check(!lights() && !paused && !find('[data-window-changer-original]') &&
        renderer.render===Renderer.prototype.render && renderer.layout===Renderer.prototype.layout,'disposed');
      fixture.report({checks});
    }catch(e){fail(e);}
  };
  fixture.report({ready:true});
}catch(e){fail(e);}
