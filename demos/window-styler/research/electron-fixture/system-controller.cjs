// Use the real controller on a private desktop. No fixture extension or manual attach.
const {app, BrowserWindow, Menu}=require('electron');
const fs=require('node:fs'), path=require('node:path');
const out=path.resolve(__dirname,'../../out/electron05');
const dir=fs.mkdtempSync(path.join(out,'auto-system-'));
app.setPath('userData',path.join(dir,'profile'));
const log=path.join(out,'frame-controller.jsonl');
fs.writeFileSync(log,'');
const record=(...row)=>fs.appendFileSync(log,JSON.stringify(row)+'\n');
const live=[];
async function create(name,options) {
  const win=new BrowserWindow({title:name,...options});
  live.push(win);
  win.on('closed',()=>record(name,'closed'));
  const fixture=path.join(dir,name+'.html');
  fs.writeFileSync(fixture,'<!doctype html><title>'+name+'</title><input value="draft">');
  await win.loadFile(fixture);
  if(!win.isVisible()) win.show();
  record(name,win.isVisible(),win.getParentWindow()===(options.parent??null),
    await win.webContents.executeJavaScript('document.querySelector("input").value'));
  return win;
}
app.whenReady().then(async()=>{
  Menu.setApplicationMenu(null);
  const main=await create('main',{show:true});
  const child=await create('child',{show:false,parent:main,maximizable:false});
  await create('tool',{show:false,parent:child,resizable:false,minimizable:false,maximizable:false});
  record('ready');
}).catch(error=>{record('failed',error.stack);app.exit(1)});
app.on('window-all-closed',()=>app.quit());
