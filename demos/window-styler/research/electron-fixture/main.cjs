const {app, BrowserWindow, ipcMain} = require('electron');
const path = require('node:path');
const fs = require('node:fs');
const {pathToFileURL} = require('node:url');
const {once} = require('node:events');
const {createHash} = require('node:crypto');
const assert = require('node:assert/strict');
const output = fs.mkdtempSync(path.resolve(__dirname, '../../out/electron-kit/layout-'));
app.setPath('userData', path.join(output, 'profile'));
const css = process.argv.find(v => v.startsWith('--css='))?.slice(6);
const header = process.argv.includes('--electron-header');
let prepare;
const canvas = process.argv.includes('--canvas-title');
const tabbed = process.argv.includes('--tab-title');
const floating = process.argv.includes("--floating-title");
const sliding = process.argv.includes('--sliding-title');
const split = process.argv.includes('--split-title');
const dialog = process.argv.includes('--dialog-title');
const focusHandoff = tabbed && process.argv.includes('--focus-handoff');
const moduleSha256 = createHash('sha256').update(fs.readFileSync(path.resolve(__dirname, '../../dom-title-layout.mjs'))).digest('hex');
const evidence = {header, canvas, tabbed, dialog, split, sliding, floating, electron:process.versions.electron, moduleSha256, events:[], observations:[]};
const log = path.join(output, 'layout.json');
function finish(error) {
  evidence.error = error ? String(error.stack || error) : null;
  fs.writeFileSync(log, JSON.stringify(evidence, null, 2));
  app.exit(error ? 1 : 0);
}
process.on('uncaughtException', finish);
process.on('unhandledRejection', finish);
setTimeout(() => finish(Error('fixture timed out')), 18000).unref();

function create(parent) {
  const options = {show:false, frame:false, parent, width:dialog ? 400 : 860, height:510,
    webPreferences:{sandbox:true, contextIsolation:true, nodeIntegration:false,
      preload:path.join(__dirname, 'preload.cjs')}};
  const win = new BrowserWindow(header ? prepare({...options, titleBarStyle:'hidden',
    titleBarOverlay:{color:'#ffffff', height:36}}) : options);
  win.webContents.setWindowOpenHandler(() => ({action:'deny'}));
  win.webContents.on('will-navigate', e => e.preventDefault());
  win.webContents.on('render-process-gone', (_, details) => finish(Error(details.reason)));
  win.on('close', e => e.preventDefault());
  return win;
}

// Route test input to this isolated renderer only. No desktop input API.
ipcMain.handle('fixture:input', async (e, type, x, y) => {
  assert.ok(tabbed && e.senderFrame === e.sender.mainFrame);
  const win = BrowserWindow.fromWebContents(e.sender);
  assert.ok(win);
  if (!win.isVisible()) await once(win, 'show');
  if (!e.sender.isFocused()) e.sender.focus();
  if (type === 'escape') {
    for (const key of ['keyDown','keyUp']) e.sender.sendInputEvent({type:key, keyCode:'Escape'});
    return;
  }
  if (type === 'keyDown' || type === 'keyUp') {
    e.sender.sendInputEvent({type, keyCode:'Space'});
    return;
  }
  assert.ok(type === 'mouseDown' || type === 'mouseUp');
  const [width, height] = win.getContentSize();
  assert.ok(Number.isInteger(x) && Number.isInteger(y) && x >= 0 && y >= 0 && x < width && y < height);
  e.sender.sendInputEvent({type, x, y, button:'left', clickCount:1});
});

ipcMain.handle('fixture:command', async (e, action) => {
  const win = BrowserWindow.fromWebContents(e.sender);
  assert.equal(e.senderFrame, e.sender.mainFrame);
  assert.ok(['toggle','minimize','close'].includes(action));
  const event = action === 'toggle' ? (win.isMaximized() ? 'unmaximize' : 'maximize') : action;
  const done = once(win, event);
  win[event]();
  await done;
  evidence.events.push(event);
  if (event === 'minimize') {
    const restored = once(win, 'restore');
    win.restore();
    await restored;
    evidence.events.push('restore');
  }
  return event;
});

async function check(win, role) {
  const result = new Promise((resolve, reject) => {
    const listener = (event, data) => {
      if (event.sender !== win.webContents) return;
      ipcMain.off('fixture:report', listener);
      evidence.observations.push({role, ...data});
      if (data.error) reject(Error(data.error));
      else resolve();
    };
    ipcMain.on('fixture:report', listener);
  });
  const ready = once(win, 'ready-to-show');
  await win.loadFile(path.join(__dirname, header ? 'header.html' : canvas ? 'canvas.html' : floating ? 'floating.html' : sliding ? 'sliding.html' : split ? 'split.html' : dialog ? 'dialog.html' : tabbed ? 'tabs.html' : 'index.html'), {query:{role, css:pathToFileURL(css).href}});
  if (!win.isVisible()) {
    await ready;
    win.show();
  }
  if (focusHandoff) win.webContents.focus();
  await result;
}

app.whenReady().then(async () => {
  evidence.stylesheetSha256 = createHash('sha256').update(fs.readFileSync(css)).digest('hex');
  if (header) {
    ({withoutElectronOverlay:prepare} = await import('../../dom-title-layout.mjs'));
    assert.throws(() => prepare({frame:true, titleBarOverlay:true}));
  }
  const main = create();
  if (focusHandoff) {
    await check(main, 'focus-handoff');
    assert.deepEqual(evidence.events, []);
    finish();
    return;
  }
  await check(main, 'main');
  const child = create(main);
  assert.equal(child.getParentWindow(), main);
  await check(child, 'owned');
  child.destroy();
  await check(main, 'reload');
  const commands = header || canvas ? ['maximize','unmaximize','minimize','restore','close','close','close'] : floating || sliding ? ['maximize','unmaximize','minimize','restore','close','close','close'] : split ? ['minimize','restore','close','close','close'] : dialog ? ['close','close'] : ['maximize','unmaximize','minimize','restore','close','close'];
  if (tabbed) commands.unshift('maximize', 'unmaximize');
  assert.deepEqual(evidence.events, commands);
  finish();
});
