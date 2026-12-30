const {app,BrowserWindow,ipcMain}=require('electron');
const fs=require('node:fs'), path=require('node:path');
const out=fs.mkdtempSync(path.resolve(__dirname,'../../out/electron05/owned-'));
app.setPath('userData',path.join(out,'profile'));
function finish(data){
  fs.writeFileSync(path.join(out,'result.json'),JSON.stringify(data,null,2));
  app.exit(data.error?1:0);
}
process.on('unhandledRejection',e=>finish({error:e.stack}));
setTimeout(()=>finish({error:'timeout'}),12000).unref();
app.whenReady().then(async()=>{
  const {createElectronTitleWindow}=await import('../../dom-title-layout.mjs');
  const host=createElectronTitleWindow(BrowserWindow,{show:false,webPreferences:{
    sandbox:true,contextIsolation:true,nodeIntegration:false,preload:path.join(__dirname,'preload.cjs')}});
  const {win}=host;
  win.webContents.setWindowOpenHandler(({url})=>url==='about:blank'?
    {action:'allow',overrideBrowserWindowOptions:{show:false,frame:false,parent:win}}:{action:'deny'});
  ipcMain.on('fixture:report',(event,data)=>{
    if(event.sender===win.webContents && event.senderFrame===event.sender.mainFrame) finish(data);
  });
  win.show();
  win.hide();
  host.ready();
  if(win.isVisible()) throw Error('hide did not cancel show');
  await win.loadFile(path.join(__dirname,'commit-owned.html'));
});
