// Optional, explicit launcher for a local Electron workbench on Windows.
// The debugger transport is inherited by this child only. No listener,
// external connection, renderer bridge, or change to the installation.
import {splitTemplate, mountSplit, slidingTemplate, mountSliding} from './electron-split.mjs';
import {spawn} from 'node:child_process';
import {createHash} from 'node:crypto';
import {existsSync, mkdirSync, readdirSync, readFileSync, realpathSync, writeFileSync} from 'node:fs';
import {dirname, join, resolve} from 'node:path';
import {pathToFileURL} from 'node:url';

// This function is serialized into a top-level Electron page. The workbench
// constructs its floating editor nodes in the opener's realm.
function mount(entry, moduleFactory) {
  if (window !== top) return;
  const key = Symbol.for('WindowChanger.Workbench.v1');
  const matches = view => view.location.protocol === 'vscode-file:' &&
    view.location.hostname === 'vscode-app' && decodeURIComponent(view.location.pathname).toLowerCase() === entry;
  if (location.href === 'about:blank' && opener) {
    // An initial empty document can be replaced by a second about:blank
    // document in the same Window. Bind the document that owns the new row.
    const notify = () => {
      try { if (matches(opener)) opener[key]?.owned(window); } catch { /* unrelated origin */ }
    };
    window.addEventListener('load', notify, {once:true});
    notify();
    return;
  }
  if (!matches(window) || window[key]) return;
  const {installWorkbenchTitleLayout, followAuxiliaryWorkbench} = moduleFactory();
  const children = new Map();
  let main;
  const ready = new MutationObserver(connect);
  function connect() {
    if (!document.body) return;
    ready.disconnect();
    main = installWorkbenchTitleLayout();
  }
  ready.observe(document, {childList:true, subtree:true});
  connect();
  function dispose() {
    ready.disconnect();
    main?.dispose();
    for (const child of children.values()) child.stop();
    window.removeEventListener('pagehide', dispose);
    delete window[key];
  }
  Object.defineProperty(window, key, {configurable:true, value:{
    owned(view) {
      if (view.opener !== window || view !== view.top || view.location.href !== 'about:blank') return;
      const old = children.get(view);
      if (old?.doc === view.document) return;
      old?.stop();
      const doc = view.document;
      const binding = followAuxiliaryWorkbench(view, undefined, () => children.delete(view));
      children.set(view, {doc, stop:binding.dispose});
    },
    dispose
  }});
  window.addEventListener('pagehide', dispose, {once:true});
}

// Keep the renderer code in one place. The standalone module has named
// function exports only. Wrap it in a private scope, with no renderer imports.
function renderer(executable, split, archive) {
  if (split) {
    const file = archive ?? join(dirname(executable), 'resources/app.asar');
    const main = split === 'sliding' ? null : splitTemplate(file);
    let sliding;
    if (main) {
      // The sliding dialog is optional. Older packages can have only
      // the split page, with an independent lifetime and role table.
      try { sliding = slidingTemplate(file); } catch { sliding = null; }
    } else sliding = slidingTemplate(file);
    const layout = readFileSync(new URL('./dom-title-layout.mjs', import.meta.url), 'utf8')
      .replace(/^export function /gm, 'function ');
    return '(()=>{const init=()=>{\n'+layout+'\nreturn installTitleLayout;};\n'+
      (main ? '('+mountSplit.toString()+')('+JSON.stringify(main)+',init);\n' : '')+
      (sliding ? '('+mountSliding.toString()+')('+JSON.stringify(sliding)+',init);\n' : '')+'})()';
  }
  const entry = workbenchEntry(executable);
  const layout = readFileSync(new URL('./dom-title-layout.mjs', import.meta.url), 'utf8')
    .replace(/^export function /gm, 'function ');
  return '(' + mount.toString() + ')(' + JSON.stringify(entry) + ',()=>{\n' + layout +
    '\nreturn {installWorkbenchTitleLayout, followAuxiliaryWorkbench};})';
}

function workbenchEntry(executable) {
  const root = join(dirname(executable), 'resources/app/out/vs');
  const entries = readdirSync(root, {withFileTypes:true}).filter(d => d.isDirectory())
    .map(d => join(root, d.name, 'electron-browser/workbench/workbench.html'))
    .filter(file => existsSync(file) && readFileSync(file, 'utf8').includes('src="./workbench.js"'));
  if (entries.length !== 1) throw Error('Expected one local Electron workbench with a desktop HTML entry');
  return '/' + realpathSync(entries[0]).replaceAll('\\', '/').toLowerCase();
}

function launchEnvironment() {
  const env = {...process.env};
  for (const key of Object.keys(env))
    if (/^(VSCODE_IPC_HOOK_CLI|ELECTRON_RUN_AS_NODE|VSCODE_PORTABLE)$/i.test(key)) delete env[key];
  return env;
}

// Set the native frame policy before BrowserWindow creation. No CDP or DOM changes.
export function launchNativeWorkbench(executable, directory) {
  const app = realpathSync(executable);
  workbenchEntry(app);
  const root = resolve(directory);
  const profile = join(root, 'profile');
  const settings = join(profile, 'User', 'settings.json');
  if (!existsSync(profile)) {
    mkdirSync(dirname(settings), {recursive:true});
    writeFileSync(settings, JSON.stringify({'window.titleBarStyle':'native'}, null, 2), {flag:'wx'});
  } else if (JSON.parse(readFileSync(settings, 'utf8'))?.['window.titleBarStyle'] !== 'native') {
    throw Error('Expected a native title in the isolated workbench profile: ' + settings);
  }
  return spawn(app, ['--user-data-dir=' + profile, '--extensions-dir=' + join(root, 'extensions'),
    '--new-window'], {env:launchEnvironment(), stdio:'ignore', detached:true});
}

export class Workbench {
  #serial = 0;
  #pending = new Map();
  #mounted = new Map();
  #released = false;
  #writer;
  #source;

  constructor(executable, directory, flags = [], {split = false, archive} = {}) {
    const app = realpathSync(executable);
    this.#source = renderer(app, split, archive);
    const root = resolve(directory);
    const profile = join(root, 'profile');
    const extensions = join(root, 'extensions');
    const env = launchEnvironment();
    const options = split ? [] : ['--extensions-dir=' + extensions, '--new-window'];
    this.child = spawn(app, ['--remote-debugging-pipe', '--user-data-dir=' + profile, ...options, ...flags],
      {env, stdio:['ignore', 'inherit', 'inherit', 'pipe', 'pipe'], windowsHide:true});
    if (!this.child.pid) {
      this.ready = new Promise((_, reject) => this.child.once('error', reject));
      return;
    }
    const [, , , writer, reader] = this.child.stdio;
    this.#writer = writer;
    const closed = () => {
      this.#released = true;
      for (const {reject} of this.#pending.values()) reject(Error('Workbench pipe closed'));
      this.#pending.clear();
      this.#mounted.clear();
    };
    writer.on('error', closed);
    reader.on('error', closed);
    this.child.once('exit', closed);
    let buffer = '';
    reader.setEncoding('utf8').on('data', chunk => {
      const records = (buffer + chunk).split('\0');
      buffer = records.pop();
      for (const record of records) {
        const message = JSON.parse(record);
        const waiter = this.#pending.get(message.id);
        if (waiter) {
          this.#pending.delete(message.id);
          if (message.error) waiter.reject(Error(waiter.method + ': ' + message.error.message));
          else waiter.resolve(message.result);
        } else if (message.method) this.event(message);
      }
    });
    this.ready = this.send('Target.setAutoAttach', {
      autoAttach:true, waitForDebuggerOnStart:true, flatten:true,
      filter:[{type:'page', exclude:false}, {exclude:true}]
    });
  }

  send(method, params = {}, sessionId) {
    return new Promise((resolve, reject) => {
      if (!this.#writer.writable) return reject(Error('Workbench pipe not available'));
      const id = ++this.#serial;
      this.#pending.set(id, {resolve, reject, method});
      this.#writer.write(JSON.stringify({id, method, params, sessionId}) + '\0');
    });
  }

  install(session) {
    // Activate the page agent before registering, including in the
    // initially empty document of an owned editor.
    return Promise.all([
      this.send('Page.enable', {}, session),
      this.send('Page.addScriptToEvaluateOnNewDocument',
        {source:this.#source, runImmediately:true}, session)
    ]).then(([, registration]) => registration);
  }

  event({method, params}) {
    if (method === 'Target.detachedFromTarget') this.#mounted.delete(params.sessionId);
    if (method !== 'Target.attachedToTarget') return;
    const sid = params.sessionId;
    if (!this.#released && params.targetInfo.type === 'page') {
      const registration = this.install(sid);
      this.#mounted.set(sid, registration);
      registration.catch(error => {
        if (this.#mounted.delete(sid)) console.warn(error.message);
      });
    }
    // Electron can defer the registration reply until the first navigation.
    // Queue resume immediately after registration, never await it first.
    this.send('Runtime.runIfWaitingForDebugger', {}, sid).catch(error => {
      if (this.#mounted.has(sid)) console.warn(error.message);
    });
  }

  async restore() {
    if (this.#released) return;
    this.#released = true;
    await Promise.all([...this.#mounted].map(async ([sid, registration]) => {
      try {
        const {identifier} = await registration;
        await this.send('Page.removeScriptToEvaluateOnNewDocument', {identifier}, sid);
        const result = await this.send('Runtime.evaluate', {
          expression:'window[Symbol.for("WindowChanger.Workbench.v1")]?.dispose()'
        }, sid);
        if (result.exceptionDetails) throw Error('Could not restore the workbench title');
      } catch (error) {
        if (this.#mounted.has(sid)) throw error;
      }
    }));
    await this.send('Target.setAutoAttach', {autoAttach:false, waitForDebuggerOnStart:false, flatten:true});
    // Keep the two handles alive until normal exit. Closing them here would
    // ask Electron to quit, including any unsaved editors.
  }
}

if (process.argv[1] && pathToFileURL(process.argv[1]).href === import.meta.url) {
  const split = process.argv[2] === '--sliding' ? 'sliding' : process.argv[2] === '--split';
  const native = process.argv[2] === '--native';
  if (process.platform !== 'win32' || process.argv.length !== (split || native ? 4 : 3))
    throw Error('Usage: node electron-workbench.mjs [--native|--split|--sliding] "C:\\path\\to\\workbench.exe"');
  const app = realpathSync(process.argv[split || native ? 3 : 2]);
  const name = createHash('sha256').update(app.toLowerCase()).digest('hex').slice(0, 16);
  const dir = join(process.env.LOCALAPPDATA, 'WindowChanger', 'Workbenches', name);
  if (native) {
    const child = launchNativeWorkbench(app, dir + '-native');
    child.once('spawn', () => {
      console.log('Native workbench PID ' + child.pid);
      child.unref();
    });
  } else {
    const user = join(dir, 'profile', 'User');
    if (!split && !existsSync(join(dir, 'profile'))) {
      mkdirSync(user, {recursive:true});
      writeFileSync(join(user, 'settings.json'), JSON.stringify({
        'window.titleBarStyle':'custom', 'window.controlsStyle':'custom'
      }, null, 2), {flag:'wx'});
    }
    const session = new Workbench(app, dir, [], {split});
    session.child.on('exit', code => {
      process.stdin.pause();
      process.exitCode = code ?? 1;
    });
    await session.ready;
    function restore() {
      process.stdin.pause();
      session.restore().then(() => console.log('Original titles restored.')).catch(console.error);
    }
    process.on('SIGINT', restore);
    if (process.stdin.isTTY) {
      console.log('Press Enter to restore titles. Keep this launcher open until the workbench exits.');
      process.stdin.once('data', restore);
    }
  }
}
