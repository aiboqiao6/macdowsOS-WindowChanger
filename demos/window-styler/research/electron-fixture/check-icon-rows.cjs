const checkFace=require('./check-lamp-face.cjs');
const {app,BrowserWindow,Menu,session}=require('electron');
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const out=process.env.ROW_TEST,report=path.join(out,'report.log');
fs.writeFileSync(report,'');
const note=(...args)=>fs.appendFileSync(report,JSON.stringify(args)+'\n');
const profile=fs.mkdtempSync(path.join(out,'test-'));
app.setPath('userData',profile);
app.on('window-all-closed',()=>{});
const wait=ms=>new Promise(resolve=>setTimeout(resolve,ms));
function make(split) {
 const icon=(role,kind)=>split ?
  `<div class="operation-icon" data-key="${role}"><img class="operation-icon-img" src="../dist/${kind}.test.svg" alt=""></div>` :
  `<div data-key="${role}" class="win-icon-box ${role==='close'?'icon-close':''}"><svg class="icon"><use xlink:href="#general_${kind}_16_1"></use></svg></div>`;
 const pair=icon('min',split?'minimize':'minimum')+(split?'':icon('max','maximum'))+icon('close',split?'close-icon':'close');
 if(split) return `<div class="login-container-wrap">
    <div class="login-page-left drag"><div class="page-content"><div class="login-brand"><span id="brand">Workspace</span></div></div></div>
    <div class="login-page-right"><div class="drag-area"><div id="strip" class="login-icon">${pair}</div></div>
    <div class="page-content"><div class="login-account-view"><div id="body">Settings</div>
    <div class="login-right-footer" id="footer">Footer</div></div></div></div>
    <div id="mask" hidden style="position:fixed;inset:0;z-index:1000;background:#aaa"></div>
    </div>`;
 return `<div class="tab-page-header"><button class="tab-page-left-icon" id="menu">+</button>
  <div id="tabs" class="tab-bar"><button id="tab">Document</button></div><div id="strip" class="tab-win-icon">${pair}</div></div>`;
}
function setup(){
 const byId=id=>document.getElementById(id);
 window.events=[];
 const init=()=>document.querySelectorAll('[data-key],button').forEach(b=>b.onclick=()=>events.push(b.dataset.key||b.id));
 init();
 window.rebuild=()=>{ const s=byId('strip'),copy=s.cloneNode(true);s.replaceWith(copy);init();};
 window.metrics=()=>{
  const box=e=>{const r=e.getBoundingClientRect();return [r.left,r.top,r.width,r.height]};
  const targets=Array.from(byId('strip').children,b=>{
   const cs=getComputedStyle(b,'::before'),[x,y,w,h]=box(b);
   return [b.dataset.key,x,y,w,h,cs.width,cs.height,cs.backgroundColor,
    document.elementFromPoint(x+w/2,y+h/2)?.closest('[data-key]')===b,
    getComputedStyle(b.firstElementChild).display,getComputedStyle(b).getPropertyValue('-webkit-app-region')];
  }).sort((a,b)=>a[1]-b[1]);
  const body=['brand','body','footer','menu','tabs'].map(k=>byId(k)?box(byId(k)):null);
  const frame=document.body.firstElementChild;
  return {targets,body,inset:frame.getBoundingClientRect().left+parseFloat(getComputedStyle(frame).borderLeftWidth)};
 };
}
async function test(split,owner){
 const layout=split?'split-images':'flex-symbols',label=layout+(owner?'-owned':'');
 const css=ext=>fs.readFileSync(path.join(out,layout+'.'+ext+'.css'),'utf8');
 const html=path.join(profile,label+'.html');
 fs.writeFileSync(html,`<!doctype html><meta charset="utf-8">
  <meta http-equiv="Content-Security-Policy" content="default-src 'none';style-src 'unsafe-inline';script-src 'unsafe-inline';">
  <style>*{box-sizing:border-box} body{margin:0;font:15px Segoe UI;background:#fafafa}
  button{-webkit-app-region:no-drag} ${css('base')}</style><style id="lamps">${css('extra')}</style>
  ${make(split)}<script>(${setup.toString()})();</script>`);
 const win=new BrowserWindow({parent:owner,frame:false,show:false,useContentSize:true,width:split?700:590,
    height:split?440:155,webPreferences:{sandbox:true,nodeIntegration:false,contextIsolation:true,backgroundThrottling:false}});
 const wc=win.webContents,js=x=>wc.executeJavaScript(x),metrics=()=>js('metrics()');
 await win.loadFile(html);
 const first=await metrics();
 note(label,'hidden',first);
 const roles=split?['close','min']:['close','min','max'];
 const colors=['rgb(255, 95, 87)','rgb(255, 189, 46)','rgb(40, 200, 64)'];
 function check(m){
  assert.deepEqual(m.targets.map(k=>k[0]),roles);
  assert(Math.abs(m.targets[0][1]+10-m.inset-18)<.01);
  for(const [i,t] of m.targets.entries()){
   assert(Math.abs(t[1]-m.targets[0][1]-20*i)<.01);
   assert.equal(t[2],m.targets[0][2]);
   assert.deepEqual(t.slice(3,10),[20,20,'12px','12px',colors[i],true,'none']);
  }
  if(split)assert(m.body[0][1]>=m.targets[0][2]+20);
  else assert(m.body[3][0]>=m.targets.at(-1)[1]+20);
 }
 check(first);
 win.show();win.focus();await wait(110);
 const current=await metrics();
 check(current);
 assert.deepEqual(first.targets,current.targets);
 fs.writeFileSync(path.join(out,label+'.png'),(await wc.capturePage()).toPNG());
 for(const [role,x,y,w,h] of current.targets){
  const pt={x:Math.round(x+w/2),y:Math.round(y+h/2),button:'left',clickCount:1};
  await checkFace(wc,pt,role,out,label);
  await wait(24);
 }
 await wait(50);
 const calls=await js('events.slice()');
 note(label,'clicked',calls);
 assert.deepEqual(calls,roles);
 await js("document.getElementById('lamps').disabled=true");
 const base=await metrics();
 note(label,'baseline',base.body);
 if(split)assert.deepEqual(base.body,current.body);
 else assert(current.body[4][2]>=base.body[4][2]);
 await js("document.getElementById('lamps').disabled=false;rebuild();document.body.style.colorScheme='dark'");
 win.setContentSize(split?535:328,split?380:155);await wait(80);
 check(await metrics());
 if(!split){
  await js(`document.querySelector('[data-key=max] use').setAttributeNS('http://www.w3.org/1999/xlink','xlink:href','#general_window_16_1')`);
  check(await metrics());
  await js(`document.querySelector('[data-key=min] use').setAttributeNS('http://www.w3.org/1999/xlink','xlink:href','#general_audio_16_1')`);
 }else{
  assert(await js(`(()=>{const mask=document.getElementById('mask');mask.hidden=false;
    const key=document.querySelector('[data-key=close]').getBoundingClientRect();
    const top=document.elementFromPoint(key.x+10,key.y+10)===mask;mask.hidden=true;return top})()`));
  await js(`document.querySelector('[data-key=min] img').src='../dist/mute.test.svg'`);
 }
 assert((await metrics()).targets.every(t=>t[9]!=='none'));
 note(label,'pass');
 return win;
}
app.whenReady().then(async()=>{
 Menu.setApplicationMenu(null);
 note(process.versions.electron,process.versions.chrome);
 session.defaultSession.webRequest.onBeforeRequest({urls:['http://*/*','https://*/*']},(_,cb)=>cb({cancel:true}));
 const main=await test(false);
 const child=await test(true,main);
 child.destroy();main.destroy();
 note('pass');app.exit(0);
}).catch(err=>{note(err.stack);app.exit(1)});

