const {app,BrowserWindow,protocol} = require('electron');
const {join} = require('node:path');
const {readFileSync,writeFileSync} = require('node:fs');
const opt = n => process.argv.find(x=>x.startsWith('--'+n+'=')).slice(n.length+3);
const out = opt('result-dir');
const template = JSON.parse(readFileSync(join(out,'template.json')));
const css = readFileSync(opt('title-css'),'utf8');
const tabs=template.tabs;
const source=readFileSync(join(__dirname,'tabs.html'),'utf8');
const action=(id,role)=>'<div class="'+tabs.command+'" id="'+id+'"><svg><use xlink:href="#'+template.icons[role]+'"/></svg></div>';
const html='<main>'+source.split('<template id="title">')[1].split('</template>')[0]
  .replace('<div class="tab-win-icon"></div>','<div class="tab-win-icon">'+action('min',0)+action('max',2)+action('close',3)+'</div>')
  .replace('<button type="button">Close tab', '<button id="tab" type="button">Close tab')+'<input value="test"></main>';
const checks = [];
async function verify() {
  const find = s=>document.querySelector(s);
  const lamps = ()=>find('window-changer-lights');
  const keys = ()=>lamps()?.shadowRoot?.querySelectorAll('button');
  const log=[];
  const check=(ok,name)=>{if(!ok)throw Error(name);log.push(name);};
  const turn=()=>new Promise(resolve=>setTimeout(resolve,25));
  const group=()=>find('#close').parentElement;
  const valid=()=>keys()?.length===3 && keys()[0].getBoundingClientRect().left===8 && group().inert &&
    getComputedStyle(group()).display==='none' && !find('#tab').inert;
  await turn();
  check(valid(),'first layout');
  const counts=[];
  for(const id of ['tab','close','min','max'])find('#'+id).onclick=()=>counts.push(id);
  for(const id of ['tab','close','min','max'])find('#'+id).click();
  check(counts.join()==='tab','tab remains independent');
  for(const key of keys())key.click();
  check(counts.join()==='tab,close,min,max','window callbacks');
  const old=keys()[0];
  const use=find('#max use');
  use.setAttribute('href','#tab-close');
  await turn();
  check(!lamps() && !group().inert,'unrelated symbol');
  use.removeAttribute('href');
  await turn();
  old.click();
  check(valid() && counts.length===4,'restore command identity');
  group().prepend(find('#close'));
  document.documentElement.dir='rtl';
  await turn();
  keys()[0].click();
  check(valid() && counts.join()==='tab,close,min,max,close','mirrored and reordered');
  const main=find('main');
  main.replaceWith(main.cloneNode(true));
  await turn();
  check(valid() && document.querySelectorAll('window-changer-lights').length===1,'cloned root');
  check(find('input').value==='test','body retained');
  window[Symbol.for('WindowChanger.Workbench.v1')].dispose();
  check(!lamps() && !group().inert && group().getClientRects().length,'release');
  return log;
}
function finish(error) {
  writeFileSync(join(out,'result.json'),JSON.stringify({checks,error:error?.stack??null},null,2));
  app.exit(error?1:0);
}
app.whenReady().then(async () => {
  // Handle all HTTP in this process. No listening port or application code.
  protocol.handle('http',request => {
    const path = new URL(request.url).pathname;
    if (path === '/') return new Response('<!doctype html><style>html,body{margin:0;height:100%}*{box-sizing:border-box}button{app-region:no-drag}'+css+
      '</style><body>'+html+'<script src="'+template.script+'"></script><script src="'+tabs.chunk+'"></script>',
      {headers:{'Content-Type':'text/html'}});
    if (path === template.script || path === tabs.chunk) return new Response('', {headers:{'Content-Type':'application/javascript'}});
    return new Response('',{status:404});
  });
  const windows=[];
  for(const role of ['main','owned','reload']){
    const win = role === 'reload' ? windows[0] : new BrowserWindow({parent:windows[0],frame:false,
      show:false, width:850,height:510, webPreferences:{sandbox:true,contextIsolation:true,nodeIntegration:false}});
    windows.push(win);
    await win.loadURL('http://127.0.0.1:38234/');
    win.show();
    checks.push({role, values:await win.webContents.executeJavaScript('('+verify.toString()+')()')});
  }
  finish();
}).catch(finish);


