import {installElectronTitle} from '../../dom-title-layout.mjs';
const checks=[];
function check(ok,label){if(!ok) throw Error(label);checks.push(label);}
const first=doc=>doc.querySelector('window-changer-lights')?.shadowRoot.firstElementChild;
const controller=()=>({render(fn){fn();},refresh(fn){this.render(fn);}});
async function run(){
  const main=controller(), owned=controller(), host=installElectronTitle(main,null,{kind:'workbench'});
  const pane=()=>document.querySelector('.split-view-view');
  const template=()=>document.querySelector('template').content.cloneNode(true);
  main.render(()=>pane().append(template()));
  const original=first(document);
  check(host.ready()&&original&&!pane().hasAttribute('data-window-changer-pending'),'workbench pending first commit');
  const child=window.open('about:blank');
  if(!child.document.body)await new Promise(done=>child.addEventListener('load',done,{once:true}));
  const doc=child.document;
  doc.head.append(document.querySelector('style').cloneNode(true));
  const root=()=>doc.querySelector('[role=application]');
  const binding=installElectronTitle(owned,root,{kind:'auxiliary'});
  owned.render(()=>{
    const div=document.createElement('div');
    div.className='monaco-workbench';div.role='application';div.style.cssText='display:flex;flex-direction:column';
    div.append(template());doc.body.append(div);
  });
  if (!doc.documentElement.clientWidth) {
    check(!binding.ready(),'parked at zero width');
    await new Promise(resolve=>child.addEventListener('resize',resolve,{once:true}));
  }
  const prev=first(doc);
  if(!prev) throw Error(JSON.stringify([child===child.top,child.opener===window,root() instanceof HTMLElement,
    root().ownerDocument===child.document,doc.body.querySelectorAll(':scope > div[role=application]').length,
    doc.documentElement.clientWidth,child.innerWidth,doc.body.outerHTML.slice(0,700),
    [...doc.querySelectorAll('*')].map(n=>[n.tagName,n.clientWidth,n.clientHeight,getComputedStyle(n).display])]));
  check(binding.ready() && prev && first(document)===original,'opener-owned workbench');
  let calls=0;
  owned.refresh(()=>{
    root().replaceWith(root().cloneNode(true));
    root().querySelector('.window-close').onclick=()=>++calls;
  });
  check(binding.ready() && first(doc)!==prev && root().querySelectorAll('window-changer-lights').length===1,'deep clone');
  prev.click();first(doc).click();
  check(calls===1 && first(document)===original,'owner command isolation');
  const extra=document.createElement('div');extra.role='application';
  owned.refresh(()=>doc.body.append(extra));
  check(!binding.ready()&&!first(doc)&&!root().querySelector('.window-controls-container').inert,'duplicate root rollback');
  owned.refresh(()=>extra.remove());
  check(binding.ready(),'unique again');
  main.refresh(()=>pane().replaceWith(pane().cloneNode(true)));
  check(host.ready()&&original!==first(document),'new top pane');
  const later=()=>{};
  owned.render=later;
  binding.dispose();host.dispose();
  check(!first(doc)&&!first(document)&&owned.render===later,'restore without overwriting newer method');
  child.close();
  fixture.report({checks});
}
run().catch(e=>fixture.report({checks,error:e.stack}));
