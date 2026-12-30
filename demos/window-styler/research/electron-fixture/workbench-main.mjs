// Development entry point for the disposable, local workbench fixture.
// All observation stays inside this Electron instance. No debug port or
// additional privileged API is exposed to the workbench.
import {app} from 'electron';
import {appendFileSync, existsSync, writeFileSync} from 'node:fs';
import {dirname, join, basename} from 'node:path';
import {fileURLToPath} from 'node:url';
const dir = dirname(dirname(fileURLToPath(import.meta.url)));
if (app.isPackaged || !basename(dir).startsWith('workbench-') ||
    !existsSync(join(dir,'manifest.json')) || !existsSync(join(dir,'profile','User','settings.json')))
  throw new Error('Expected a disposable development workbench');
app.setPath('userData',join(dir,'profile'));
const log = (event, data={}) => appendFileSync(join(dir,'events.jsonl'),JSON.stringify({event,...data})+'\n');
log('start',{version:process.versions.electron});
const fail = error => {
  log('error',{message:String(error).slice(0,300)});
  app.exit(1);
};
setTimeout(() => fail('No result in the allotted interval'),28000).unref();
const subscriber = existsSync(join(dir,'app','workbench-subscriber.mjs')) ?
  await import('./workbench-subscriber.mjs') : null;
const windows = new Map();
app.on('browser-window-created',(_e, win) => {
  const id = win.id;
  let stop;
  windows.set(id,win);
  win.once('closed', () => windows.delete(id));
  // The inactive desktop has no operator to bring a minimized test window back.
  win.once('minimize', () => setTimeout(() => {
    if (!win.isDestroyed() && win.isMinimized()) win.restore();
  }, 120));
  for (const name of ['ready-to-show','show','maximize','unmaximize','minimize','restore','close','closed'])
    win.on(name, () => log(name,{id}));
  win.webContents.on('console-message', event => {
    if (!event.message?.startsWith('TitleCheck ')) return;
    try {
      const data = JSON.parse(event.message.slice(11));
      log('renderer',{id,...data});
      if (data.shot && ['before','mounted','restored','mirror','reload','auxiliary'].includes(data.shot)) {
        const target = data.shot === 'auxiliary' ? [...windows.values()].find(child => child !== win) : win;
        const {width,height} = target.getContentBounds();
        target.webContents.capturePage({x:0,y:0,width,height:Math.min(height,Math.ceil(data.height))}).then(image => {
          if (image.isEmpty()) return fail('Empty title capture');
          const pixels = image.toBitmap();
          let red = 0;
          for (let i=0; i<pixels.length; i+=4)
            if (pixels[i] === 0x57 && pixels[i+1] === 0x5f && pixels[i+2] === 0xff) ++red;
          writeFileSync(join(dir,data.shot+'.png'),image.toPNG());
          log('capture',{id:target.id,name:data.shot,red});
        }).catch(fail);
      }
      if (data.trace && subscriber && !stop) {
        const targets = data.auxiliary ? [...windows.values()].filter(child => child !== win) : [win];
        if (targets.length !== 1) throw Error('Expected exactly one frame source');
        stop = subscriber.subscribe(targets[0],data,dir,log,fail);
      }
      if (data.traceEnd && stop) { stop(); stop = undefined; }
      if (data.reload === true) win.webContents.reload();
      if (data.pass === false) fail(data.failure);
    } catch(error) { fail(error); }
  });
});
await import('./out/main.js');
