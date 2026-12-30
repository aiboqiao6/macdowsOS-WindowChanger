const {app,Menu,BrowserWindow}=require('electron'), fs=require('fs'), path=require('path');
const inspect=require('./test.node');
const name=process.argv.find(s=>s.startsWith('--case=')).slice(7);
const dir=path.join(__dirname,name);
if(name.includes('uia'))app.commandLine.appendSwitch('enable-features','UiaProvider');
const read=(h)=>new Promise((resolve,reject)=>require('child_process').execFile(path.join(__dirname,'Walk.exe'),[h.readBigUInt64LE().toString(),String(process.pid),'fixture'],{timeout:14000},(err,out,stderr)=>{record('walk '+(err||'')+stderr+'\n'+out);if(err)reject(err);else resolve(out)}));
app.setPath('userData',path.join(dir,'profile'));
const record=(value)=>fs.appendFileSync(path.join(dir,'result.log'),value+'\n');
const wait=ms=>new Promise(r=>setTimeout(r,ms));
app.whenReady().then(async()=>{
 Menu.setApplicationMenu(null);
 const win=new BrowserWindow({width:940,height:480,titleBarStyle:'hidden',titleBarOverlay:{color:'#e6e6e6',symbolColor:'#222222',height:36},webPreferences:{sandbox:true,contextIsolation:true,nodeIntegration:false}});
 let closes=0;
 win.on('close',e=>{closes++;e.preventDefault()});
 await win.loadURL('data:text/html;charset=utf-8,'+encodeURIComponent('<html><title>Window test</title><body style="margin:0"><div style="height:36px;background:#e6e6e6;-webkit-app-region:drag"></div><button onclick="window.clicked=(window.clicked||0)+1">Allowed button</button><input type=text value="text"></body></html>'));
 const h=win.getNativeWindowHandle();
 app.setAccessibilitySupportEnabled(true);
 await wait(850);
 record(inspect(h,1));
 await wait(950);
 const state=()=>{const info=inspect(h,2);record(info);return info.includes('bar=1')};
 if(!state())throw new Error("adapter not published");
 const check=async()=>{await read(h);await wait(180);record('clicked='+await win.webContents.executeJavaScript('window.clicked||0')+' close='+closes);};
 record(inspect(h,6));await check();
 for(let i=0;i<2;i++) {
   record(inspect(h,4));await wait(950);if(!state())throw new Error('lost lights');await check();
 }
 record(inspect(h,5));await wait(250);record('close='+closes);
 record(inspect(h,3));record(inspect(h,7));await wait(120);await read(h);record('end');
 win.destroy();app.exit(0);
}).catch(e=>{record(e.stack);app.exit(1)});
