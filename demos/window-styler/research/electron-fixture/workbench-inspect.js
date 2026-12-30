// Only layout metadata for this fresh window, never user or document text.
const log = data => console.log('TitleCheck '+JSON.stringify(data));
const inspect = node => {
  const style = getComputedStyle(node);
  const typed = node.computedStyleMap();
  return {
    element:node.localName, classes:[...node.classList].slice(0,8),
    first:node.parentElement?.firstElementChild === node,
    position:style.position, display:style.display,
    horizontal:[typed.get('left')?.toString(),typed.get('right')?.toString()],
    vertical:[typed.get('top')?.toString(),typed.get('bottom')?.toString()],
    size:[node.clientWidth,node.clientHeight], width:typed.get('width')?.toString(),
    direction:style.flexDirection, justify:style.justifyContent,
    padding:[style.paddingLeft,style.paddingRight], transform:style.transform,
    region:style.webkitAppRegion
  };
};
let scheduled = false;
const observer = new MutationObserver(() => {
  const group = document.querySelector('.part.titlebar .window-controls-container');
  if (!group || scheduled) return;
  scheduled = true;
  observer.disconnect();
  requestAnimationFrame(() => {
    const row = group.closest('.titlebar-container');
    const tree = [];
    for(let node=group;node;node=node.parentElement) tree.push(inspect(node));
    log({tree,overlay:!!navigator.windowControlsOverlay?.visible,buttons:[...group.children].map(inspect),
      fields:[...row.children].map(inspect),shot:'before',height:row.clientHeight});
    setTimeout(() => { log({pass:true}); window.close(); }, 1000);
  });
});
log({started:true});
observer.observe(document.body,{childList:true,subtree:true});
setTimeout(() => {
  if (!scheduled) log({pass:false,failure:'no local controls',titles:document.querySelectorAll('.part.titlebar').length});
},14000);
