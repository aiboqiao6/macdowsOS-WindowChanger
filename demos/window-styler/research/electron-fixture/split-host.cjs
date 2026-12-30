const {app,BrowserWindow,protocol} = require('electron');
const {join} = require('node:path');
const {readFileSync,writeFileSync} = require('node:fs');
const opt = n => process.argv.find(x=>x.startsWith('--'+n+'=')).slice(n.length+3);
const out = opt('result-dir');
const template = JSON.parse(readFileSync(join(out,'template.json')));
const css = readFileSync(opt('title-css'),'utf8');
const html = readFileSync(join(__dirname,'split.html'),'utf8').split('<main>')[1].split('</main>')[0]
  .replace('id="min"><img>', 'id="min"><img src="'+template.minimize+'">')
  .replace('id="close"><img>', 'id="close"><img src="'+template.close+'">');
const checks = [];
async function verify() {
  const red = () => document.querySelector('window-changer-lights')?.shadowRoot.firstElementChild;
  const tool = document.querySelector('.login-icon'), close = document.querySelector('#close');
  const log = [];
  const check = (ok,name) => { if (!ok) throw Error(name); log.push(name); };
  const valid = () => red() && tool.inert && getComputedStyle(tool).display === 'none' &&
    Math.round(red().getBoundingClientRect().left - 8) === document.querySelector('main > div').clientLeft;
  let clicks = 0;
  close.onclick = () => ++clicks;
  check(valid(),'first layout');
  close.click();
  check(clicks === 0, 'original suppressed');
  red().click();
  check(clicks === 1, 'close');
  tool.prepend(close);
  await Promise.resolve();
  red().click();
  check(clicks === 2,'command order');
  const old = red();
  const img = close.firstElementChild, src = img.src;
  img.src = '/other.svg';
  await Promise.resolve();
  check(!red() && !tool.inert,'role lost');
  img.src = src;
  await Promise.resolve();
  old.click();
  check(valid() && clicks === 2,'role restored');
  const cover = document.createElement('div');
  cover.className = 'login-auto-login-mask';
  document.querySelector('main').append(cover);
  red().click();
  check(clicks === 2 && red().disabled,'cover');
  cover.remove();
  await Promise.resolve();
  check(valid() && !red().disabled,'uncovered');
  const main = document.querySelector('main');
  main.replaceWith(main.cloneNode(true));
  await Promise.resolve();
  check(document.querySelectorAll('window-changer-lights').length === 1 &&
    document.querySelector('.login-icon').inert,'remount');
  window[Symbol.for('WindowChanger.Workbench.v1')].dispose();
  check(!red() && !document.querySelector('.login-icon').inert,'release');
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
    if (path === template.page) return new Response('<!doctype html><style>body{margin:0}'+css+
      '</style><body><main>'+html+'</main><script src="'+template.script+'"></script>',
      {headers:{'Content-Type':'text/html'}});
    if (path === template.script) return new Response('', {headers:{'Content-Type':'application/javascript'}});
    return new Response('',{status:404});
  });
  const windows=[];
  for(const role of ['main','owned','reload']){
    const win = role === 'reload' ? windows[0] : new BrowserWindow({parent:windows[0],frame:false,
      show:false, width:850,height:510, webPreferences:{sandbox:true,contextIsolation:true,nodeIntegration:false}});
    windows.push(win);
    await win.loadURL('http://127.0.0.1:38234'+template.page);
    win.show();
    checks.push({role, values:await win.webContents.executeJavaScript('('+verify.toString()+')()')});
  }
  finish();
}).catch(finish);
