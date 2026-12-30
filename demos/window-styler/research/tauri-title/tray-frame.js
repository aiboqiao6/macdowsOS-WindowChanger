// An actual Tauri native document. The external fixture owns the
// visibility transitions. Do not start the test controller until ready.
const {window: api, core} = window.__TAURI__;
const win = api.getCurrentWindow();
document.querySelector('#slot').hidden = true;
try {
  await win.setDecorations(true);
  await win.show();
  await core.invoke('frame_snapshot', {stage: 'tray ready'});
} catch (error) {
  await core.invoke('finish', {result: 'FAIL tray ' + error});
}
