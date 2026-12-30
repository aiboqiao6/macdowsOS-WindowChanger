const {app,BrowserWindow}=require('electron');
const path=require('node:path');
const fs=require('node:fs');
const out=process.argv[2];
const mode=process.argv[3] || 'dialog';
const checks=[];
function finish(error){
  fs.writeFileSync(path.join(out,mode+'-result.json'),JSON.stringify({checks,error:error?.stack||null},null,2));
  app.exit(error ? 1 : 0);
}
app.whenReady().then(async()=>{
  const windows=[];
  for (const role of ['main','owned','reload']) {
    const w=role==='reload'?windows[0]:new BrowserWindow({parent:windows[0],show:false,frame:false,
      width:mode==='dialog'?400:780,height:320,useContentSize:true,
      webPreferences:{sandbox:true,nodeIntegration:false,contextIsolation:true}});
    windows.push(w);
    await w.loadFile(path.join(out,mode+'.html'));
    w.show();
    const values=await w.webContents.executeJavaScript('window.verifyTitle()');
    checks.push({role,values});
  }
  finish();
}).catch(finish);

