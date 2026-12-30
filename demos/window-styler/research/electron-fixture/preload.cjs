const {contextBridge, ipcRenderer, webFrame} = require('electron');
contextBridge.exposeInMainWorld('fixture', {
  zoom: () => webFrame.getZoomFactor(),
  input: (type, x, y) => ipcRenderer.invoke('fixture:input', type, x, y),
  command: action => ipcRenderer.invoke('fixture:command', action),
  report: data => ipcRenderer.send('fixture:report', data)
});
