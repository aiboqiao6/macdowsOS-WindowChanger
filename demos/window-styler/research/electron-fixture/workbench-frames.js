import {installWorkbenchTitleLayout} from './dom-title-layout.js';
import {traceTitle} from './workbench-frame-stages.js';
const log = data => console.log('TitleCheck '+JSON.stringify(data));
const binding = installWorkbenchTitleLayout();
async function test(group) {
  const rebound = await traceTitle(group,binding);
  rebound.dispose();
  log({pass:true});
  window.close();
}
const start = new MutationObserver(() => {
  const group = document.querySelector('.part.titlebar .window-controls-container');
  if (!group?.querySelector('.window-close')) return;
  start.disconnect();
  test(group).catch(error => log({pass:false,failure:String(error)}));
});
start.observe(document.body,{childList:true,subtree:true});
