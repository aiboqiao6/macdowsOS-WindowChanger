const {app,BrowserWindow,protocol} = require('electron');
const {join} = require('node:path');
const {readFileSync,writeFileSync} = require('node:fs');
const opt = n => process.argv.find(x=>x.startsWith('--'+n+'=')).slice(n.length+3);
const out = opt('result-dir');
const template = JSON.parse(readFileSync(join(out,'template.json')));
const css = readFileSync(opt('title-css'),'utf8');
const markup = readFileSync(join(__dirname,'sliding.html'),'utf8');
let html = markup.slice(markup.indexOf('<div class="video-look'),markup.indexOf('<script type='))
  .replace('video-look video-look-Show', template.parent+' video-look-Show')
  .replace('class="video-wrap"', 'class="'+template.slot+'"');
for(const [id,icon] of [['min',0],['max',2],['close',3]]) {
  html = html.replace(new RegExp('<div class="video-icon-box" id="'+id+'">[^<]+'),
    '<div class="'+template.command+'" id="'+id+'"><svg><use xlink:href="#'+template.icons[icon]+'"/></svg>');
}
const checks = [];
async function verify() {
  const find = s=>document.querySelector(s);
  const lamps = ()=>find('window-changer-lights');
  const keys = ()=>lamps()?.shadowRoot?.querySelectorAll('button');
  const wrap = ()=>find('[role=dialog]');
  const log=[];
  const check=(ok,name)=>{ if(!ok)throw Error(name);log.push(name); };
  const turn=()=>new Promise(resolve=>setTimeout(resolve,25));
  const valid=()=>keys()?.length===3 && keys()[0].getBoundingClientRect().left===8 &&
    find('#close').inert && find('#min').parentElement.inert && !find('#pin').inert;
  await turn();
  check(valid(),'left edge');
  const counts=[];
  for (const id of ['pin','shortcuts','min','max','close']) find('#'+id).onclick=()=>counts.push(id);
  for(const id of ['pin','shortcuts','min','max','close']) find('#'+id).click();
  check(counts.join()==='pin,shortcuts','originals and tools');
  for(const key of keys()) key.click();
  check(counts.join()==='pin,shortcuts,close,min,max','original callbacks');
  const old=keys()[0];
  const use=find('#max use');
  const icon=use.getAttributeNS('http://www.w3.org/1999/xlink','href');
  use.setAttribute('href','#business');
  await turn();
  check(!lamps() && !find('#close').inert,'unknown command');
  use.setAttribute('href',icon);
  await turn();
  old.click();
  check(valid() && counts.length===5,'recovered');
  const max=find('#max').parentElement;
  max.remove();
  await turn();
  check(keys().length===2 && !max.inert,'two commands');
  find('#close').before(max);
  await turn();
  check(valid(),'three commands');
  const panel=wrap().parentElement;
  panel.classList.add('video-look-hide');
  await turn();
  keys()[0].click();
  check(keys()[0].disabled && counts.length===5,'retracted');
  panel.classList.remove('video-look-hide');
  panel.dir='rtl';
  await turn();
  check(valid() && !keys()[0].disabled,'mirrored');
  wrap().replaceWith(wrap().cloneNode(true));
  await turn();
  check(valid() && document.querySelectorAll('window-changer-lights').length===1,'cloned dialog');
  window[Symbol.for('WindowChanger.Workbench.v1')].dispose();
  check(!lamps() && !find('#close').inert && !find('#min').parentElement.inert,'release');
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
    if (path === '/') return new Response('<!doctype html><style>html,body{margin:0;height:100%}.video-wrap{position:fixed;inset:0}'+css+
      '</style><body>'+html+'<script src="'+template.script+'"></script><script src="'+template.chunk+'"></script>',
      {headers:{'Content-Type':'text/html'}});
    if (path === template.script || path === template.chunk) return new Response('', {headers:{'Content-Type':'application/javascript'}});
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
