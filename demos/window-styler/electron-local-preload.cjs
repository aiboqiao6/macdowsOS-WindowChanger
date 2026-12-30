// Use in the isolated sandbox preload of an opted-in local document only.
if (process.isMainFrame && process.contextIsolated && process.sandboxed) {
  const {contextBridge,ipcRenderer} = require('electron');
  const channel = 'window-changer:local-caption:v1';
  const send = verb => (id,revision) => ipcRenderer.invoke(channel,verb,id,revision);
  contextBridge.exposeInMainWorld('windowChangerCaption', {
    open:() => ipcRenderer.invoke(channel,'open'),
    ready:send('ready'), close:send('close'), minimize:send('minimize'), maximizeRestore:send('maximizeRestore'),
    watch(callback) {
      const receive = (_,state) => callback(state);
      ipcRenderer.on(channel,receive);
      return () => ipcRenderer.removeListener(channel,receive);
    }
  });
}
