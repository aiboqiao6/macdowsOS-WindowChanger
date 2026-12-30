(mode => {
  const checkRoots=mode==='--roots', checkSiblings=mode==='--siblings';
  if (window !== top || (!opener && location.protocol !== 'vscode-file:')) return;
  const child=!!opener, key=Symbol.for('WindowChanger.Workbench.v1');
  const report=event=>console.log('Fixture '+JSON.stringify({child,...event}));
  const mainHost=()=>document.querySelector('.part.titlebar window-changer-lights');
  const tick=()=>new Promise(done=>requestAnimationFrame(done));
  const wait=ms=>new Promise(done=>setTimeout(done,ms));
  const check=(ok,name)=>{if(!ok) throw Error(name)};
  function until(root,match,name) {
    if(match())return Promise.resolve();
    return new Promise((done,fail)=>{
      const limit=setTimeout(()=>{watch.disconnect();fail(Error('waiting: '+name))},7300);
      const watch=new MutationObserver(()=>{
        if(match()){watch.disconnect();clearTimeout(limit);done()}
      });
      watch.observe(root,{childList:true,attributes:true,subtree:true});
    });
  }
  const group=()=>document.querySelector('.part.titlebar .window-controls-container');
  const btn=()=>mainHost()?.shadowRoot.querySelectorAll('button');
  async function run(){
    report({phase:'entry',path:location.pathname,ready:document.readyState,binding:!!window[key]});
    if(child) {
      const initial = document;
      window.addEventListener('load',()=>report({phase:'child-load',same:initial===document}),{once:true});
      await new Promise(resolve=>window.addEventListener('load',resolve,{once:true}));

    }
    await until(document,()=>group()?.querySelector('.window-close'),'original controls');
    const original=group(), row=original.closest('.titlebar-container');
    const max=original.querySelector('.window-max-restore');
    function verify(phase){
      const host=mainHost(),keys=btn(),rect=host?.getBoundingClientRect();
      const hit=!!keys && [...keys].every(b=>{
        const r=b.getBoundingClientRect();
        return document.elementFromPoint(r.left+r.width/2,r.top+r.height/2)===host;
      });
      report({phase,left:rect?.left,top:rect?.top,lights:keys?.length,hit,hidden:!original.offsetWidth,inert:original.inert,
        root:document.body.firstElementChild?.className?.slice(0,58),role:document.body.firstElementChild?.getAttribute('role')});
      check(keys?.length===3 && host.parentElement===row && rect.left===0 && rect.top===0 && hit &&
        original.inert && getComputedStyle(original).display==='none',phase);
    }
    await tick();
    verify('first title');
    if (mode==='--branches' && !child) {
      await wait(800);
      const branch=row.closest('.monaco-split-view2.vertical');
      check(branch,'missing vertical title split');
      let forwarded=0;
      original.addEventListener('click',e=>{++forwarded;e.stopImmediatePropagation()},true);
      const probe=async (phase,change,expected)=>{
        const old=btn()[2];
        const before=forwarded;
        change();
        old.click();
        await tick();
        verify(phase);
        const count=forwarded-before;
        report({phase,forwarded:count,same:old===btn()[2]});
        return count===expected;
      };
      const removed=await probe('vertical restored',()=>{
        branch.classList.remove('vertical');
        branch.classList.add('vertical');
      },0);
      const other=await probe('ordinary class',()=>{
        branch.classList.add('fixture-mode');
        branch.classList.remove('fixture-mode');
      },1);
      const duplicate=document.createElement('div');
      duplicate.hidden=true;
      document.body.append(duplicate);
      await tick();
      const conflict=await probe('brief duplicate',()=>{
        duplicate.classList.add('monaco-workbench');
        duplicate.classList.remove('monaco-workbench');
      },0);
      duplicate.remove();
      await tick();
      const inserted=await probe('temporary root',()=>{
        duplicate.className='monaco-workbench';
        document.body.append(duplicate);
        duplicate.remove();
      },0);
      const preceded=await probe('temporary first pane',()=>{
        const slot=row.closest('.split-view-view');
        slot.before(duplicate);
        duplicate.remove();
      },0);
      const current=btn()[2];
      window.verifyReturnedTitle=()=>{
        const before=forwarded;
        current.click();
        const restored=!mainHost() && !original.inert && !!original.offsetWidth && before===forwarded;
        setTimeout(()=>window.close(),350);
        return {restored,removed,other,conflict};
      };
      report({release:true,phase:'branches',removed,other,conflict,inserted,preceded});
      return;
    }
    if (checkSiblings) {
      const strip=mainHost(), red=btn()[0], calls=[];
      original.addEventListener('click',e=>calls.push(e.target===max?'toggle':'close'),true);
      const stable=phase=>{
        verify(phase);
        check(strip===mainHost() && red===btn()[0] && !calls.length,'unrelated window changed');
      };
      const returned=()=>{
        const visible=!mainHost() && !original.inert && original.offsetWidth>0;
        red.click();
        return visible && calls.length===0;
      };
      if(child) {
        opener.dispatchEvent(new CustomEvent('fixture-sibling',{detail:{view:window,stable,returned,red,calls}}));
        return;
      }
      const openEditor=()=>new Promise((resolve,reject)=>{
        const limit=setTimeout(()=>reject(Error('missing sibling')),6000);
        window.addEventListener('fixture-sibling',e=>{clearTimeout(limit);resolve(e.detail)},{once:true});
        const target=document.activeElement || document.body;
        for(const type of ['keydown','keyup'])
          target.dispatchEvent(new KeyboardEvent(type,{key:'F9',code:'F9',keyCode:120,which:120,
            ctrlKey:true,altKey:true,shiftKey:true,bubbles:true,cancelable:true,view:window}));
      });
      await wait(850);
      const first=await openEditor();
      const second=await openEditor();
      check(first.view!==second.view,'expected distinct windows');
      first.stable('first sibling');
      second.stable('second sibling');
      stable('parent with two children');
      const hidden=new Promise((resolve,reject)=>{
        const limit=setTimeout(()=>reject(Error('first editor did not close')),5000);
        first.view.addEventListener('pagehide',()=>{clearTimeout(limit);resolve()},{once:true});
      });
      first.red.click();
      check(first.calls.join()==='close','wrong close dispatch');
      await hidden;
      second.stable('sibling after close');
      const third=await openEditor();
      check(third.view!==second.view && third.view!==first.view,'expected fresh window');
      second.stable('sibling after reopen');
      third.stable('new editor');
      stable('parent after reopen');
      window.verifyReturnedTitle=()=>{
        const parent=returned(),survivor=second.returned(),replacement=third.returned();
        setTimeout(()=>window.close(),350);
        return {restored:parent && survivor && replacement,parent,survivor,replacement};
      };
      report({release:true,phase:'siblings',closed:first.calls,otherCalls:[calls,second.calls,third.calls]});
      return;
    }
    await document.fonts.ready;
    await wait(700);
    if (child && checkRoots) {
      const slot=row.closest('.monaco-workbench[role=application]');
      check(slot?.parentElement===document.body,'direct application root');
      const sibling=opener.document.createElement('div');
      sibling.hidden=true;
      document.body.append(sibling);
      await tick();
      const old=btn()[2], parent=opener.document.querySelector('.part.titlebar window-changer-lights');
      let fired=0;
      const block=e=>{++fired;e.stopImmediatePropagation()};
      original.addEventListener('click',block,true);
      sibling.setAttribute('role','application');
      old.click();
      await tick();
      const returned=()=>!mainHost() && !original.inert && !!original.offsetWidth;
      report({phase:'late duplicate',fired,returned:returned()});
      check(!fired && returned(),'ambiguous application roots must retire old commands');
      sibling.removeAttribute('role');
      await tick();
      verify('late duplicate removed');
      const retired=btn()[2];
      slot.removeAttribute('role');
      slot.setAttribute('role','application');
      retired.click();
      await tick();
      check(!fired && retired!==btn()[2],'role round trip cancels old command');
      slot.removeAttribute('role');
      await tick();
      check(returned(),'application role removed');
      slot.setAttribute('role','application');
      await tick();
      verify('application role restored');
      // Replace the outer application container without recreating the
      // editor, then let the framework supply the role in a later task.
      const previous=btn()[2], replacement=slot.cloneNode(false);
      replacement.removeAttribute('role');
      slot.replaceWith(replacement);
      replacement.append(...slot.childNodes);
      await tick();
      check(returned(),'new application root waiting for role');
      replacement.setAttribute('role','application');
      await tick();
      verify('replacement with delayed role');
      previous.click();
      replacement.replaceWith(slot);
      slot.append(...replacement.childNodes);
      await tick();
      verify('original application root returned');
      old.click();
      retired.click();
      original.removeEventListener('click',block,true);
      sibling.remove();
      check(!fired && parent===opener.document.querySelector('.part.titlebar window-changer-lights'),
            'retired commands and owner isolation');
      report({phase:'application role changes',fired,ownerStable:true});
    }
    const strip=mainHost(),red=btn()[0];
    let calls=[];
    original.addEventListener('click',e=>calls.push(e.target===max?'toggle':e.target.classList.contains('window-close')?'close':'other'),true);
    const samples={frames:0,bad:0,original:0,retired:0};
    let last=strip,stop=false;
    function inspect() {
      if(stop)return;
      ++samples.frames;
      const current=mainHost();
      if(last!==current){++samples.retired;last=current}
      if(!current || current.getBoundingClientRect().left!==0) {
        if(++samples.bad===1)report({phase:'invalid frame',width:document.documentElement.clientWidth,row:row.clientWidth,
          root:row.parentElement.clientWidth,offset:current?.getBoundingClientRect().left,order:getComputedStyle(row).flexDirection});
      }
      if(!original.inert || original.offsetWidth)++samples.original;
      requestAnimationFrame(inspect);
    }
    inspect();
    const block=e=>e.stopImmediatePropagation();
    original.addEventListener('click',block,true);
    for(const b of original.children)b.click();
    original.removeEventListener('click',block,true);
    check(!calls.length,'stale original commands');
    row.dir='rtl';
    await tick();
    verify('mirror');
    row.removeAttribute('dir');
    await tick();
    check(mainHost()===strip && btn()[0]===red,'same lamps');
    const toggle=async (state)=>{
      btn()[2].click();
      await until(max,()=>max.classList.contains('codicon-chrome-'+state),state);
      await tick();
      verify('after '+state);
    };
    if(child) {
      const compact=row.querySelector('.codicon-screen-full');
      check(compact,'compact action');
      compact.click();
      await until(row,()=>row.querySelector('.codicon-screen-normal'),'compact title');
      await tick();
      verify('compact');
      row.querySelector('.codicon-screen-normal').click();
      await until(row,()=>row.querySelector('.codicon-screen-full'),'ordinary title');
      await tick();
      verify('ordinary');
      await toggle('restore');
      await toggle('maximize');
      await wait(280);
      stop=true;
      check(!samples.bad && !samples.original,'child transition');
      if (red!==btn()[0]) {
        red.click();
        check(calls.join()==='toggle,toggle','retired button');
      }
      report({phase:'child close',samples,calls,retained:red===btn()[0],disabled:btn()[0].disabled});
      opener.dispatchEvent(new CustomEvent('fixture-child-ok',{detail:window}));
      btn()[0].click();
      report({phase:'child dispatch',calls});
      check(calls.join()==='toggle,toggle,close','child close dispatch');
      return;
    }
    const center=row.querySelector('.command-center-center');
    check(center && center.checkVisibility(),'command center');
    (center.querySelector('.action-label') || center).click();
    const input=()=>document.querySelector('.quick-input-widget input');
    await until(document.body,()=>input()?.checkVisibility(),'quick input');
    await tick();
    const editor=input();
    editor.value='Title selection';
    editor.dispatchEvent(new InputEvent('input',{bubbles:true,inputType:'insertText',data:editor.value}));
    await tick();
    editor.setSelectionRange(2,7);
    row.dir='rtl';
    await tick();
    check(editor===input() && editor.value==='Title selection' && editor.selectionStart===2 &&
      editor.selectionEnd===7 && !!mainHost(),'search selection');
    row.removeAttribute('dir');
    editor.blur();
    await tick();
    const menu=row.querySelector('.menubar-menu-button');
    check(menu?.checkVisibility(),'menu');
    for (const type of ['mousedown','mouseup'])
      menu.dispatchEvent(new MouseEvent(type,{bubbles:true,cancelable:true,view:window,button:0}));
    await until(document.body,()=>document.querySelector('.menubar-menu-items-holder [role=menuitem]')?.checkVisibility(),'menu opened');
    document.body.dispatchEvent(new MouseEvent('mousedown',{bubbles:true,view:window,button:0}));
    check(!calls.length,'tool isolation');
    report({phase:'tools',search:true,menu:true,windowCalls:calls.length});
    await toggle('restore');
    await toggle('maximize');
    await wait(370);
    check(calls.join()==='toggle,toggle','parent max');
    const done=new Promise((resolve,reject)=>{
      const timer=setTimeout(()=>reject(Error('child did not close')),7200);
      window.addEventListener('fixture-child-ok',e=>{report({phase:'owner waiting'});e.detail.addEventListener('pagehide',()=>{report({phase:'child hidden'});clearTimeout(timer);resolve()},{once:true})},{once:true});
    });
    const target = document.activeElement || document.body;
    for (const type of ['keydown','keyup'])
      target.dispatchEvent(new KeyboardEvent(type,{key:'F9',code:'F9',keyCode:120,which:120,
        ctrlKey:true,altKey:true,shiftKey:true,bubbles:true,cancelable:true,view:window}));
    report({phase:'open child'});
    await done;
    await wait(250);
    check(!!mainHost() && calls.join()==='toggle,toggle','owner isolation');
    stop=true;
    check(!samples.bad && !samples.original,'parent transition');
    const writes = [];
    const idle = new MutationObserver(batch=>writes.push(...batch));
    idle.observe(mainHost(),{attributes:true,childList:true});
    idle.observe(mainHost().shadowRoot,{attributes:true,childList:true,subtree:true});
    idle.observe(original,{attributes:true,attributeFilter:['inert','data-window-changer-original']});
    report({phase:'quiet'});
    await wait(850);
    idle.disconnect();
    report({phase:'idle',writes:writes.length});
    check(!writes.length,'idle refresh');
    const current=btn()[0];
    window.verifyReturnedTitle=()=>{
      current.click();
      const restored=!mainHost() && !original.inert && !!original.offsetWidth && calls.length===2;
      setTimeout(()=>window.close(),350);
      return {restored,calls};
    };
    report({release:true,samples,calls});
  }
  run().catch(e=>report({error:e.message, stack:e.stack?.slice(0,160)}));
})