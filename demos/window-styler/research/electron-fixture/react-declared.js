import * as React from 'react';
import {createRoot} from 'react-dom/client';
import {flushSync} from 'react-dom';
import {createReactTitleLayout} from './dom-title-layout.mjs';

const h = React.createElement, child = location.search === '?dialog';
const title = createReactTitleLayout(React);
const root = createRoot(document.querySelector('#slot'));
const keys = () => [...(document.querySelector('window-changer-lights')?.shadowRoot.children ?? [])];
let helps=0, calls=0, last, operation;
function Caption({step}) {
  const ref = title.useTitle();
  const actions = child ? ['close'] : ['maximize-restore','close','minimize'];
  return h('div',{ref},h('header',{dir:step===2?'rtl':'ltr',
    style:{display:step===3?'grid':'flex',gridTemplateColumns:'1fr max-content',
      position:'fixed',inset:'0 0 auto',height:36,boxSizing:'border-box',paddingInline:6,justifyContent:'flex-end'}},
    h('div',{'data-window-drag':'',style:{flex:'auto',WebkitAppRegion:'drag'}},'Title'),
    h('div',{className:'controls',style:{WebkitAppRegion:'no-drag'}},
      h('button',{type:'button','data-window-tool':'',onClick:()=>++helps},'Help'),
      actions.map(action=>h('button',{key:action,type:'button','data-window-action':action,
        disabled:step===1 && action==='close',onClick:()=>{
          last=step; ++calls; operation=fixture.command(action);
        }},action)))));
}
function check(ok,msg){if(!ok) throw Error(msg)}
async function run(){
  for(const step of [1,2,3]){
    flushSync(()=>root.render(h(React.StrictMode,null,h(Caption,{step}))));
    check(title.ready() && keys().length===(child?1:3),'layout '+step);
    check(keys()[0].disabled===(step===1),'permission '+step);
    document.querySelector('[data-window-tool]').click();
    if(step===1){
      await fixture.command('ready');
      keys()[0].click();
      check(!calls,'disabled close');
    }
    if(step===2&&!child) {
      for(const i of [2,2,1]){keys()[i].click(); await operation; check(last===step,'updated handler');}
    }
  }
  keys()[0].click(); await operation;
  check(last===3,'close handler');
  title.dispose();
  check(!keys().length && document.querySelector('[data-window-action]').checkVisibility(),'restore');
  root.unmount();
  fixture.report({child,calls,helps,react:React.version});
}
run().catch(e=>fixture.report({error:e.message+' '+e.stack}));
