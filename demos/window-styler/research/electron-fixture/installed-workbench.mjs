// Launch on the existing inactive desktop runner in a fresh directory.
import {execFile} from 'node:child_process';
import {Workbench} from '../../electron-workbench.mjs';
import {appendFileSync, readFileSync, mkdirSync, writeFileSync, realpathSync} from 'node:fs';
import {resolve,dirname,join} from 'node:path';
import {createHash} from 'node:crypto';
const app=realpathSync(process.argv[2]);
const resource=join(dirname(app),'resources','app');
const version=JSON.parse(readFileSync(join(resource,'package.json'),'utf8')).version;
const profile=resolve('profile'),extensions=resolve('extensions');
mkdirSync(profile);
mkdirSync(join(profile,'User'));
mkdirSync(extensions);
writeFileSync(join(profile,'User/settings.json'),JSON.stringify({
 'window.titleBarStyle':'custom','window.controlsStyle':'custom','window.restoreWindows':'none',
 'window.newWindowDimensions':'default','workbench.startupEditor':'none','workbench.enableExperiments':false,
 'telemetry.telemetryLevel':'off','extensions.autoCheckUpdates':false,'extensions.autoUpdate':false,'update.mode':'none'
}));
writeFileSync(join(profile,'User/keybindings.json'),JSON.stringify([{key:'ctrl+alt+shift+f9', command:process.argv[3]==='--reload'?'workbench.action.reloadWindow':'workbench.action.newEmptyEditorWindow'}]));
const log=event=>appendFileSync('events.jsonl',JSON.stringify(event)+'\n');

const reload=process.argv[3]==='--reload';
const source = readFileSync(new URL(reload ? './installed-reload.js' : './installed-check.js', import.meta.url),'utf8');
const check = reload ? source : source+'('+JSON.stringify(process.argv[3] || '')+');';
let passed=false, valid=true, main;
function failed(error) {
  log({error:error.message});
  process.exit(1);
}
class Survey extends Workbench {
  install(sid) {
    const registration = super.install(sid);
    this.send('Runtime.enable',{},sid).catch(failed);
    this.send('Page.addScriptToEvaluateOnNewDocument',{source:check,runImmediately:true},sid).catch(failed);
    return registration;
  }

  event(message) {
    super.event(message);
    const {method,params,sessionId}=message;
    if(method==='Runtime.consoleAPICalled') {
      const data=params.args[0]?.value;
      if(typeof data==='string' && data.startsWith('Fixture ')) {
        const item=JSON.parse(data.slice(8));
        log(item);
        if (item.error) process.exit(1);
        if (item.phase==='quiet') this.usage=process.cpuUsage();
        if (item.phase==='idle') log({idleLauncherCpuUs:process.cpuUsage(this.usage),rss:process.memoryUsage.rss()});
        if (reload && item.minimized) {
          if(this.restoredOnce) return failed(Error('Lost test configuration on reload'));
          this.restoredOnce=true;
          setTimeout(()=>execFile('python',['-B',join(import.meta.dirname,'restore-workbench.py'),
            String(this.child.pid)],{windowsHide:true},(error,stdout)=>{
              if (error) return failed(error);
              log({external:stdout.trim()});
              this.send('Runtime.evaluate',{
                expression:'window.dispatchEvent(new Event("fixture-restored"))'
              },sessionId).catch(failed);
            }),450);
        }
        if (reload && item.closed) passed=true;
        if (item.release) {
          if(item.phase==='branches') valid=item.removed && item.other && item.conflict && item.inserted && item.preceded;
          main=sessionId;
          this.restore().then(()=>{passed=valid;log({released:true})}).catch(failed);
        }
      }
    }
    if(method==='Target.attachedToTarget')
      log({opener:!!params.targetInfo.openerId,paused:params.waitingForDebugger});
  }

  async send(method,params,sid) {
    if (method==='Target.setAutoAttach' && !params.autoAttach) {
      const sample=await super.send('Runtime.evaluate',{
        expression:'window.verifyReturnedTitle()',returnByValue:true
      }, main);
      if (sample.exceptionDetails || !sample.result.value?.restored) throw Error('Original commands not restored');
      log(sample.result.value);
    }
    return super.send(method,params,sid);
  }
}
const sample = new Survey(app,process.cwd(),['--disable-extensions','--disable-updates','--disable-telemetry',
  '--skip-welcome','--skip-release-notes']);
const sha256=path=>createHash('sha256').update(readFileSync(path)).digest('hex');
log({version,pid:sample.child.pid,executable:app,
  files:Object.fromEntries([app,join(resource,'out/vs/code/electron-browser/workbench/workbench.html'),
    join(resource,'out/vs/workbench/workbench.desktop.main.js'),
    ...['electron-workbench.mjs','dom-title-layout.mjs'].map(f=>resolve(import.meta.dirname,'../..',f))
  ].map(file=>[file,sha256(file)]))});
sample.child.on('exit',code=>{log({exit:code,passed});process.exit(!code && passed?0:1)});
await sample.ready;
