(() => {
  if (window !== top || location.protocol !== 'vscode-file:') return;
  const report = data => console.log('Fixture ' + JSON.stringify(data));
  const frame = () => new Promise(done => requestAnimationFrame(done));
  const check = (ok, message) => { if (!ok) throw Error(message); };
  async function run() {
    const group = () => document.querySelector('.part.titlebar .window-controls-container');
    await new Promise(resolve => {
      const changed = new MutationObserver(() => {
        if (!group()?.querySelector('.window-close')) return;
        changed.disconnect();
        resolve();
      });
      changed.observe(document, {subtree:true, childList:true});
    });
    const original = group(), row = original.closest('.titlebar-container');
    const host = () => row.querySelector('window-changer-lights');
    const keys = () => host()?.shadowRoot.querySelectorAll('button');
    const sample = phase => {
      const left = host()?.getBoundingClientRect().left;
      report({phase, left, count:keys()?.length, inert:original.inert, width:original.offsetWidth});
      check(left === 0 && keys()?.length === 3 && original.inert && !original.offsetWidth, phase);
    };
    await frame();
    const fresh = !sessionStorage.getItem('title-reload');
    sample(fresh ? 'first' : 'reloaded');
    await new Promise(done => setTimeout(done, 1000));
    const hits = [];
    original.addEventListener('click', event => {
      hits.push(event.target.classList.contains('window-minimize') ? 'minimize' :
        event.target.classList.contains('window-close') ? 'close' : 'unexpected');
    }, true);
    if (fresh) {
      window.addEventListener('fixture-restored', async () => {
        try {
          await frame();
          sample('after minimize');
          check(hits.join() === 'minimize', 'duplicate command');
          sessionStorage.setItem('title-reload','1');
          const target=document.activeElement || document.body;
          for (const type of ['keydown','keyup'])
            target.dispatchEvent(new KeyboardEvent(type,{key:'F9',code:'F9',keyCode:120,which:120,
              ctrlKey:true,altKey:true,shiftKey:true,bubbles:true,cancelable:true,view:window}));
          report({request:'workbench.action.reloadWindow'});
        } catch (error) { report({error:error.message}); }
      }, {once:true});
      keys()[1].click();
      check(hits.join()==='minimize','yellow command');
      report({minimized:true,hits});
    } else {
      keys()[0].click();
      check(hits.join()==='close','red command');
      report({closed:true,hits});
    }
  }
  run().catch(error => report({error:error.message}));
})();
