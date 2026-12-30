// Test only. Read CSS, never the application's scripts or its profile.
const checkFace=require('./check-lamp-face.cjs');
const {app,BrowserWindow,Menu,session}=require('electron');
const fs=require('fs'),path=require('path'),assert=require('assert').strict;
const out=process.env.VUE_TEST,root=process.env.VUE_SOURCE,stage=process.env.VUE_STAGE;
const manifest=JSON.parse(fs.readFileSync(path.join(stage,'captions.json'),'utf8'));
const note=(...x)=>fs.appendFileSync(path.join(out,'report.log'),JSON.stringify(x)+'\n');
const sleep=t=>new Promise(resolve=>setTimeout(resolve,t));
fs.mkdirSync(out);
app.setPath('userData',fs.mkdtempSync(path.join(out,'profile-')));
app.on('window-all-closed',()=>{});
function page(child,kind){
 if(kind==='fullscreen-close')return `<div class="td-cover"><div class="td-dialog td-dialog--fullscreen xlx-personal-edit xlx-dialog-setting">
 <div id="row" class="td-dialog__header"><a href="#" data-cmd="close" class="td-dialog__close"><i class="td-icon td-icon-close"></i></a></div>
 <div class="td-dialog__body" id="body">Content</div></div></div>`;
 if(kind==='inline-title' || kind==='inline-cancel'){
   const title=kind==='inline-title';
   return `<div class="td-cover"><div class="td-dialog ${title?'xly-dialog-url':'xly-dialog-fav'}">
   <div class="td-dialog__header" id="row">${title?'<h2 id="original">Bookmark</h2>':''}<a href="#" data-cmd="close" class="td-dialog__close"><i class="td-icon-close"></i></a></div>
   <div class="td-dialog__body" id="body">Details</div><div class="td-dialog__footer"><button>OK</button><button>Cancel</button></div></div></div>`;
 }
 return child ? `<div class="td-cover"><div class="td-dialog td-dialog--fullscreen xly-dialog-task">
 <div class="td-dialog__header" id="row"><h2 id="original">New task</h2><a href="#" data-cmd="close" class="td-dialog__close"><i class="td-icon td-icon-close"></i></a></div>
 <div id="body">Task details</div></div></div>` :
 `<div class="xly-client"><div class="xly-aside dragable"></div><div class="xly-client__main">
 <div id="row" class="xly-client__header dragable"><div class="xly-search none-dragable" id="original"><button>New</button></div>
 <div class="xly-client-operate none-dragable"><a href="#" data-cmd="min" class="none-dragable"><i class="xly-icon-minimize"></i></a>
 <a href="#"><i class="none-dragable xly-icon-maximize" data-cmd="max"></i></a>
 <a href="#" data-cmd="close" class="none-dragable"><i class="xly-icon-close"></i></a></div></div>
 <div class="xly-client__content" id="body">Downloads</div></div></div>`;
}
function init(){
 window.calls=[];
 const id=s=>document.getElementById(s);
 window.bind=()=>document.querySelectorAll('[data-cmd]').forEach(k=>k.onclick=e=>{
    e.preventDefault();calls.push(k.dataset.cmd);
    if(k.dataset.cmd==='max')k.className='none-dragable xly-icon-reduce';
 });
 bind();
 window.snapshot=()=>{
   const rect=e=>{const r=e.getBoundingClientRect();return [r.left,r.top,r.width,r.height]};
   const row=rect(id('row'));
   const lamps=Array.from(document.querySelectorAll('[data-cmd]'),key=>{
     const glyph=key.classList.contains('td-dialog__close')?key:key.querySelector('i')||key;
     const [x,y,w,h]=rect(glyph),st=getComputedStyle(glyph,'::before');
     return [key.dataset.cmd,x,y,w,h,st.width,st.height,st.backgroundColor,st.borderRadius,
         key.contains(document.elementFromPoint(x+w/2,y+h/2)),getComputedStyle(glyph).webkitAppRegion];
   }).sort((a,b)=>a[1]-b[1]);
   return {lamps,row,frame:rect(id('row').parentElement.parentElement.classList.contains('xly-client') ?
       id('row').parentElement.parentElement : id('row').parentElement),body:rect(id('body')),original:id('original') && rect(id('original'))};
 };
}
async function check(child,parent,kind=child?'dialog-slot':'font-strip'){
 const src=manifest.find(r=>r.layouts.some(h=>h.kind===kind));
 const css=fs.readFileSync(path.join(root,src.key));
 const edited=fs.readFileSync(path.join(stage,src.key));
 assert(edited.subarray(0,css.length).equals(css));
 const safe=b=>b.toString().replace(/url\([^)]*\)/gi,'none').replace(/<\/style/ig,'');
 const file=path.join(out,kind+'.html');
 fs.writeFileSync(file,`<!doctype html><meta charset="utf-8"><meta http-equiv="Content-Security-Policy" content="default-src 'none';style-src 'unsafe-inline';script-src 'unsafe-inline'">
 <style>${safe(fs.readFileSync(path.join(root,'common-style.css')))}\n${safe(css)}</style><style id="extra">${safe(edited.subarray(css.length))}</style>
 ${page(child,kind)}<script>(${init.toString()})();</script>`);
 const win=new BrowserWindow({parent,frame:false,show:false,width:child?450:850,height:200,webPreferences:{sandbox:true,nodeIntegration:false,contextIsolation:true,backgroundThrottling:false}});
 const wc=win.webContents,js=s=>wc.executeJavaScript(s);
 await win.loadFile(file);
 const expected=child?['close']:['close','min','max'];
 function verify(v){
  assert.deepEqual(v.lamps.map(x=>x[0]),expected);
  for(const [i,l] of v.lamps.entries()){
    assert.equal(l[1]+10,v.frame[0]+18+20*i);
    assert.equal(l[2],v.lamps[0][2]);
    assert.deepEqual(l.slice(3,10),[20,20,'12px','12px',['rgb(255, 95, 87)','rgb(255, 189, 46)','rgb(40, 200, 64)'][i],'50%',true]);
    if(v.original)assert(v.original[0]>=l[1]+20);
    if(child)assert.equal(l[10],'no-drag');
    assert(l[2]>=v.row[1] && l[2]+20<=v.row[1]+v.row[3]);
  }
 }
 const first=await js('snapshot()');note(kind,'pre-show',first);verify(first);
 win.show();await sleep(105);
 const visible=await js('snapshot()');assert.deepEqual(visible,first);
 fs.writeFileSync(path.join(out,kind+'.png'),(await wc.capturePage()).toPNG());
 // Coordinates are used by the input test only. Production contains CSS only.
 for(const [role,x,y,w,h] of first.lamps){
   const pt={x:Math.round(x+w/2),y:Math.round(y+h/2),button:'left',clickCount:1};
   await checkFace(wc,pt,role,out,kind);
   await sleep(45);
 }
 const calls=await js('calls.slice()');note(kind,'input',calls);assert.deepEqual(calls,expected);
 verify(await js('snapshot()'));
 const base=await js('document.querySelector("#extra").disabled=true;snapshot()');
 assert.deepEqual(base.frame,visible.frame);assert.deepEqual(base.body,visible.body);assert.deepEqual(base.row,visible.row);
 assert.notEqual(base.lamps[0][5],'12px');
 await js('document.querySelector("#extra").disabled=false;document.getElementById("row").outerHTML=document.getElementById("row").outerHTML;bind();document.body.style.colorScheme="dark"');
 win.setContentSize(child?312:580,200);await sleep(110);verify(await js('snapshot()'));
 await win.loadFile(file);verify(await js('snapshot()'));
 note(kind,'PASS refresh, rebuild, narrow, original body, reload, undo');
 return win;
}
app.whenReady().then(async()=>{
 Menu.setApplicationMenu(null);
 note(process.versions.electron,process.versions.chrome);
 session.defaultSession.webRequest.onBeforeRequest({urls:['http://*/*','https://*/*']},(_,cb)=>cb({cancel:true}));
 if(process.env.VUE_INLINE_ONLY){
   const parent=new BrowserWindow({show:false});
   for(const kind of (process.env.VUE_KINDS || 'inline-title,inline-cancel,fullscreen-close').split(',')){
     const dialog=await check(true,parent,kind);
     dialog.destroy();
   }
   parent.destroy();
 }else if(process.env.VUE_MAIN_ONLY){
   (await check(false)).destroy();
 }else{
   const main=await check(false),child=await check(true,main);
   child.destroy();main.destroy();
 }
 note('PASS');app.exit(0);
}).catch(e=>{note(e.stack);app.exit(1)});
