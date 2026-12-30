/* Import in the trusted top-level renderer that owns the custom title.
 * The host supplies its stable, full-width top slot. Nothing runs in web content
 * or subframes on its own. No native commands or renderer privileges are added. */
const owners = new WeakMap();
let headerSequence = 0;
const splitFamilies = new WeakMap();
const original = 'data-window-changer-original';
const lights = 'window-changer-lights';
const groupSelector = '.window-controls-container,[data-window-controls]';
const gridTitle = '.titlebar:not(.part):not([data-window-titlebar])';
const gridCommands = ['titlebar-close', 'titlebar-minimize', 'titlebar-maximize'];
const commandNames = ['close', 'minimize', 'maximize-restore'];
const actions = [
  ['window-close', '关闭', '#ff5f57'],
  ['window-minimize', '最小化', '#ffbd2e'],
  ['window-max-restore', '最大化或还原', '#28c840']
];

// Walk only the known title ancestry. A shadow host can change direction,
// inert state or layout without mutating the renderer inside its shadow tree.
function parentOf(element) {
  return element.assignedSlot ?? element.parentElement ?? element.getRootNode().host ?? null;
}

function blockedAbove(element, selector = '[inert],.fullscreen') {
  for (let item = element; item; item = parentOf(item))
    if (item.matches(selector)) return true;
  return false;
}

// Programmatic and queued activations can reach inert controls underneath
// showModal(). Only inspect the title and focus paths at command time. A
// modeless dialog and a modal containing this title do not block it.
function blockedByModal(host) {
  const path = new Set(), roots = new Set();
  for (let item = host; item; item = parentOf(item)) {
    path.add(item);
    roots.add(item.getRootNode());
  }
  for (let focus = host.ownerDocument.activeElement; focus?.shadowRoot; focus = focus.shadowRoot.activeElement)
    roots.add(focus.shadowRoot);
  for (const root of roots)
    for (const dialog of root.querySelectorAll('dialog:modal'))
      if (!path.has(dialog)) return true;
  return false;
}

function iconOnly(button) {
  return [...button.querySelectorAll('*')].every(e => e instanceof SVGElement &&
    e.matches('svg,g,path,line,circle,rect,polyline,polygon,title') &&
    !e.matches('[tabindex],[contenteditable],[focusable="true"],[data-tauri-drag-region],[onclick]'));
}

// Do not assign an action by position. A dialog can omit either secondary
// action, but every child of the command group must be accounted for.
function commandSet(group, candidates, allowIcons = false, tools = []) {
  const roles = [], buttons = [];
  for (const [role, button] of candidates.entries()) {
    if (button == null) continue;
    const icon = allowIcons && button instanceof HTMLElement && button.matches('div,span');
    if ((!icon && !(button instanceof HTMLButtonElement)) || button.form ||
        button.parentElement !== group || buttons.includes(button)) return;
    roles.push(role);
    buttons.push(button);
  }
  // A mixed command row is safe only when the host identifies every
  // remaining tool. Keep its node, handlers, focus and enabled state intact.
  if (!Array.isArray(tools) || roles[0] !== 0 ||
      buttons.length + tools.length !== group.children.length) return;
  const accounted = new Set(buttons);
  for (const tool of tools) {
    if (!(tool instanceof HTMLButtonElement) || tool.parentElement !== group || tool.form ||
        tool.hasAttribute('data-tauri-drag-region') || accounted.has(tool)) return;
    accounted.add(tool);
  }
  return {group, roles, buttons};
}

// Tauri's two-track title grid has an independent drag region. Only the
// three standard command IDs qualify. An SVG icon must contain no inputs.
function gridControls(row) {
  const group = row.querySelector(':scope > .controls');
  if (!group || group.children.length > gridCommands.length ||
      group.closest('form') || group.isContentEditable || group.hasAttribute('data-tauri-drag-region') ||
      group.querySelector('[tabindex],a,input,select,textarea,[contenteditable],[data-tauri-drag-region]')) return;
  const set = commandSet(group, gridCommands.map(id => group.querySelector(':scope > button#' + id)));
  if (!set || set.buttons.some(b => (b.hasAttribute('type') && b.type !== 'button') || !iconOnly(b))) return;
  return {...set, grid:true, drag:row.querySelector(':scope > [data-tauri-drag-region]')};
}

// Resolve only explicit command identities in the supplied title row.
// A tab close, an unlabeled icon or an unrelated toolbar is never inferred
// from text, program names, icon order or hit-test coordinates.
const dragRegion = '[data-tauri-drag-region],[data-window-drag]';
// A host may render a command as an icon component. Its role still
// comes from an explicit reference or declaration, never its icon or order.
function dragIcon(item) {
  return item instanceof HTMLElement && item.matches('div,span') &&
    !item.isContentEditable && !item.shadowRoot && !item.matches(dragRegion) &&
    (!item.hasAttribute('role') || item.getAttribute('role') === 'button') &&
    !item.matches('[aria-haspopup],[aria-expanded],[aria-controls],[aria-pressed]') &&
    !item.querySelector('[role=button],[data-window-drag],[data-window-action],[data-window-tool]') &&
    iconOnly(item);
}

function declaredWindowButtons(row) {
  const groups = [...row.children].filter(item => item.localName !== lights && !item.matches(dragRegion));
  if (groups.length !== 1) return;
  const group = groups[0], refs = {tools:[]};
  const names = ['close','minimize','maximizeRestore'];
  for (const button of group.children) {
    if (!(button instanceof HTMLButtonElement) &&
        !(button.hasAttribute('data-window-action') && dragIcon(button))) return;
    if (button.form || button.isContentEditable) return;
    const id = gridCommands.indexOf(button.id);
    const action = button.getAttribute('data-window-action');
    const role = action == null ? id : commandNames.indexOf(action);
    if (button.hasAttribute('data-window-tool')) {
      if (id >= 0 || action != null) return;
      refs.tools.push(button);
      continue;
    }
    if (role < 0 || (id >= 0 && id !== role) || refs[names[role]]) return;
    refs[names[role]] = button;
  }
  if (refs.close) return refs;
}

function gridArrangement(row, current, supplied = false) {
  const parts = [...row.children].filter(e => e !== current);
  if (supplied && parts[1]?.matches(dragRegion)) parts.reverse();
  const [drag, group, extra] = parts;
  const style = getComputedStyle(row);
  const tracks = row.computedStyleMap?.();
  const columns = tracks?.get('grid-template-columns')?.toString();
  // Flex layouts can retain their alignment keyword when changing to
  // grid. On a grid these are aliases of logical start and end.
  const alignment = style.justifyContent.replace(/^(?:flow|flex)-(?=start$|end$)/, '');
  const dragTrack = columns?.match(/^(auto|1fr|minmax\(0px, 1fr\)) max-content$/)?.[1] ??
    (supplied && (columns?.match(/^(1fr|minmax\(0px, 1fr\)) auto$/)?.[1] ||
                  columns?.match(/^(?:auto|max-content) (1fr|minmax\(0px, 1fr\))$/)?.[1]));
  if (extra || !drag?.matches(supplied ? dragRegion : '[data-tauri-drag-region]') || !group || (!supplied && !group.matches('.controls')) ||
      drag.matches('[data-tauri-drag-region="false"],[data-window-drag="false"]') || drag.closest('[inert]') ||
      getComputedStyle(drag).pointerEvents === 'none' ||
      style.display !== 'grid' || style.gridAutoFlow !== 'row' ||
      !['normal','stretch','start','center','end','space-between','space-around','space-evenly'].includes(alignment) ||
      !dragTrack ||
      !['none','auto'].includes(tracks.get('grid-template-rows')?.toString()) ||
      [...row.childNodes, ...group.childNodes].some(n => n.nodeType === 3 && n.textContent.trim())) return;
  // A generated third cell can push the last (RTL) lamp into a new row.
  for (const pseudo of ['::before', '::after']) {
    const cell = getComputedStyle(row, pseudo);
    if (!['none','normal'].includes(cell.content) && cell.display !== 'none' &&
        !['absolute','fixed'].includes(cell.position)) return;
  }
  for (const el of [drag, group]) {
    const child = getComputedStyle(el);
    if (child.order !== '0' || child.gridColumn !== 'auto' || child.gridRow !== 'auto' ||
        ['fixed','absolute'].includes(child.position) || child.display === 'contents' ||
        child.visibility !== 'visible' || child.display === 'none') return;
  }
  if (supplied) return {order:style.direction === 'rtl' ? '1' : '-1', dragTrack};
  return style.direction === 'rtl' ? {order:'1', columns} :
    {order:'-1', columns:'max-content ' + dragTrack};
}

// Component libraries can omit IDs and replace their SVGs on every state
// change. The host supplies the actual button references, never icon order.
function dragControls(row, current, resolveButtons, wholeRow, grid) {
  const parts = [...row.children].filter(e => e !== current);
  if (!wholeRow && parts[1]?.matches(dragRegion)) parts.reverse();
  const drag = wholeRow ? row : parts[0], group = parts.at(-1);
  if (parts.length !== (wholeRow ? 1 : 2) || !drag?.matches(dragRegion) ||
      drag.matches('[data-tauri-drag-region="false"],[data-window-drag="false"]') ||
      group.matches(dragRegion) ||
      group.closest('form') || group.isContentEditable || !['flex','inline-flex','grid'].includes(getComputedStyle(group).display) ||
      [...row.childNodes, ...group.childNodes].some(n => n.nodeType === 3 && n.textContent.trim())) return;
  const region = getComputedStyle(drag);
  if (drag.hasAttribute('data-window-drag') && region.webkitAppRegion !== 'drag') return;
  if (region.maxWidth !== 'none' || region.pointerEvents === 'none' ||
      !drag.checkVisibility({visibilityProperty:true}) || drag.closest('[inert]')) return;
  if (wholeRow) {
    // The pinned row is itself the original draggable area. Its only
    // content must be the host-supplied non-draggable action group.
    if (!row.matches('div,header') || region.position !== 'fixed' ||
        region.webkitAppRegion !== 'drag' || getComputedStyle(group).webkitAppRegion !== 'no-drag' ||
        group.matches('[tabindex],[role=button],[aria-hidden=true]')) return;
  } else if (!grid && !(Number(region.flexGrow) > 0)) return;
  const refs = resolveButtons(row);
  if (!refs) return;
  const set = commandSet(group, [refs.close, refs.minimize, refs.maximizeRestore], true, refs.tools);
  if (!set || set.buttons.some(b => (!(b instanceof HTMLButtonElement) && !dragIcon(b)) ||
      b.matches(dragRegion) ||
      b.querySelector('a,button,input,select,textarea,[contenteditable],[data-tauri-drag-region],[data-window-drag]'))) return;
  return {...set, drag, wholeRow, grid, flat:!!refs.tools?.length};
}

// An Electron drag row may contain a separate menu, a growing tab strip
// and a fixed group of icon buttons. Only the host can distinguish a tab's
// close action from a window action. Never use an icon class or its index.
function tabControls(row, current, resolveTabTitle) {
  const refs = resolveTabTitle(row);
  const tabs = refs?.tabs;
  const group = refs?.close?.parentElement;
  if (!(tabs instanceof HTMLElement) || !group || group === tabs || !row.matches('header,div') ||
      getComputedStyle(row).webkitAppRegion !== 'drag' || row.closest('form') || row.isContentEditable ||
      group.parentElement !== row || group.children.length > 3 || getComputedStyle(group).display !== 'flex' ||
      group.matches('[tabindex],[role=button],[aria-hidden=true]') ||
      [...row.childNodes, ...group.childNodes].some(n => n.nodeType === 3 && n.textContent.trim())) return;
  const parts = [...row.children].filter(e => e !== current);
  if (![2,3].includes(parts.length) || parts.at(-2) !== tabs || parts.at(-1) !== group ||
      (parts.length === 3 && getComputedStyle(parts[0]).webkitAppRegion !== 'no-drag')) return;
  const css = getComputedStyle(tabs);
  if (css.display !== 'flex' || css.flexGrow !== '1' || css.maxWidth !== 'none' ||
      !tabs.checkVisibility({visibilityProperty:true}) || tabs.closest('[inert]')) return;
  const set = commandSet(group, [refs.close, refs.minimize, refs.maximizeRestore], true);
  if (!set || set.buttons.some(b => b.isContentEditable || b.matches('[aria-hidden=true]') ||
      getComputedStyle(b).webkitAppRegion !== 'no-drag' ||
      b.querySelector('a,button,input,select,textarea,iframe,[role=button],[tabindex],[contenteditable],[onclick]'))) return;
  return {...set, drag:tabs, tabbed:true};
}

// A sliding header owns its own vertical animation. Its action strip mixes
// window commands, tooltips and business actions. Accept only explicit
// command nodes, either direct children or inside single-child triggers.
function slidingControls(title, row, current, resolve) {
  const refs = resolve(row);
  const {heading, group, separator, close, minimize, maximizeRestore} = refs ?? {};
  const direct = title === row;
  const parts = [...row.children].filter(item => item !== current);
  if (!close || !group || !heading || parts[0] !== heading || parts[1] !== group ||
      parts.slice(2).some(item => !['absolute','fixed'].includes(getComputedStyle(item).position)) ||
      row.closest('form') || row.isContentEditable || (!direct && getComputedStyle(title).webkitAppRegion !== 'drag') ||
      getComputedStyle(group).display !== 'flex' ||
      getComputedStyle(group).webkitAppRegion !== (direct ? 'no-drag' : 'drag') ||
      !titleVisible(heading) || !titleVisible(group)) return;
  const buttons = [], targets = [], roles = [];
  for (const [role, button] of [close, minimize, maximizeRestore].entries()) {
    if (!button) continue;
    if (!(button instanceof HTMLElement) || !button.matches(direct ? 'i,span,button' : 'div,span,button') || button.form ||
        button.isContentEditable || (!direct && getComputedStyle(button).webkitAppRegion !== 'no-drag') ||
        button.querySelector('a,button,input,select,textarea,iframe,[role=button],[tabindex],[contenteditable],[onclick]')) return;
    const target = button.parentElement === group ? button : button.parentElement;
    if (target?.parentElement !== group || targets.includes(target) ||
        (target !== button && (target.childElementCount !== 1 || !target.matches(direct ?
          'a:not([href],[ping],[target],[download]),a[href="javascript:;"]:not([ping],[target],[download])' : 'div,span') ||
          target.matches('[role=button],[tabindex],[onclick],[contenteditable]')))) return;
    roles.push(role);
    buttons.push(button);
    targets.push(target);
  }
  if (separator) {
    if (separator.parentElement !== group || targets.includes(separator) ||
        !separator.matches('div:empty,span:empty') || separator.matches('[role],[tabindex],[onclick]')) return;
    targets.push(separator);
  }
  return {group, buttons, roles, targets, flat:true, sliding:true, direct,
    covered:refs.retracted === true || (direct && getComputedStyle(row).transform !== 'none')};
}

// An Electron frame can reserve an empty drag strip above its navigation
// rail while a separate pane owns the command group and a compact-mode tool.
// Only inspect the first strip in each pane at a synchronous renderer commit.
function railTitle(frame, current) {
  const [leading, ...panes] = frame.children;
  const row = leading?.firstElementChild;
  const style = getComputedStyle(frame);
  const column = node => {
    const css = getComputedStyle(node);
    return css.display === 'flex' && css.flexDirection === 'column' && css.order === '0' &&
      css.flexWrap === 'nowrap' && !['absolute','fixed'].includes(css.position);
  };
  if (!row || !panes.length || !fullWidth(frame) || !unshiftedTitle(row) ||
      frame.closest('form') || frame.isContentEditable || document.fullscreenElement ||
      navigator.windowControlsOverlay?.visible || blockedAbove(row) || !titleVisible(row) ||
      style.display !== 'flex' || style.flexWrap !== 'nowrap' || style.writingMode !== 'horizontal-tb' ||
      style.flexDirection !== (style.direction === 'rtl' ? 'row-reverse' : 'row') ||
      ![leading,...panes].every(column) || [...row.children].some(child => child !== current) ||
      row.textContent.trim() || row.matches('button,a,[role=button],[tabindex]')) return {};
  const css = getComputedStyle(row);
  if (css.display !== 'flex' || css.webkitAppRegion !== 'drag' || css.order !== '0' ||
      css.flexDirection !== 'row' || css.flexWrap !== 'nowrap' || css.paddingRight !== '0px' ||
      row.clientWidth !== leading.clientWidth || !row.clientHeight ||
      [...leading.children].some(child => Number(getComputedStyle(child).order) < 0)) return {};
  return commandStrips(row, panes.map(pane => pane.firstElementChild), current);
}

const captionNames = [/^(?:关闭(?:窗口)?|close(?: window)?)$/i,
    /^(?:最小化(?:窗口)?|minimize(?: window)?)$/i,
    /^(?:最大化(?:窗口)?|还原(?:窗口)?|撤销最大化(?:窗口)?|(?:maximize|restore)(?: window)?)$/i];

// The historical renderer accepted title and data-action too. Preserve
// accessible names first, and reject conflicting role declarations.
function captionRole(child) {
  let role = -1;
  for (const key of ['aria-label','title','data-action']) {
    const text = child.getAttribute(key)?.trim();
    if (!text) continue;
    const candidate = captionNames.findIndex(re => re.test(text));
    if (candidate < 0) {
      if (key === 'aria-label') return -1;
      continue;
    }
    if (role >= 0 && role !== candidate) return -2;
    role = candidate;
  }
  return role;
}

function commandStrips(row, strips, current) {
  let next;
  for (const strip of strips) {
    if (!strip || getComputedStyle(strip).webkitAppRegion !== 'drag') continue;
    for (const group of strip.children) {
      if (group === current) continue;
      const groupCss = getComputedStyle(group);
      if (groupCss.webkitAppRegion !== 'no-drag' || groupCss.display !== 'flex' ||
          !titleVisible(group) || blockedAbove(group)) continue;
      const buttons = [null,null,null];
      for (const child of group.children) {
        const role = captionRole(child);
        if (role === -1) continue;
        if (role === -2 || buttons[role] || child.form || child.closest('form') || !child.matches('div[role=button],span[role=button],button') ||
            child.isContentEditable || child.querySelector('a,button,input,select,textarea,iframe,[role=button],[tabindex],[contenteditable],[onclick]'))
          return {};
        buttons[role] = child;
      }
      if (!buttons.some(Boolean)) continue;
      if (next || !buttons.every(Boolean)) return {};
      next = {group, buttons, targets:buttons, roles:[0,1,2], split:true, rail:true,
        direct:true, order:'-1'};
    }
  }
  return next ? {row, next} : {};
}

// Reserve a non-shrinking first flex item in the existing drag row. The
// toolkit still lays out the title, navigation controls and command strip.
function semanticHeader(row, current) {
  if (!row.matches('header,[role=banner],[data-window-titlebar]') || !fullWidth(row) || !unshiftedTitle(row) ||
      row.closest('form') || row.isContentEditable || document.fullscreenElement ||
      navigator.windowControlsOverlay?.visible || blockedAbove(row) || !titleVisible(row) ||
      [...row.childNodes].some(node => node.nodeType === 3 && node.textContent.trim())) return {};
  const css = getComputedStyle(row);
  if (css.display !== 'flex' || css.flexWrap !== 'nowrap' || css.writingMode !== 'horizontal-tb' ||
      css.flexDirection !== (css.direction === 'rtl' ? 'row-reverse' : 'row') ||
      css.order !== '0' || !row.clientHeight || row.firstElementChild === null) return {};
  const found = commandStrips(row, [row], current);
  if (!found.next) return {};
  const group = found.next.group;
  for (const item of row.children) {
    if (item === current) continue;
    const style = getComputedStyle(item);
    if (style.display === 'none') continue;
    if (style.order !== '0' || !['static','relative'].includes(style.position) ||
        style.transform !== 'none' || style.translate !== 'none') return {};
    if (item === group) continue;
    // Never consume a second command set or an interactive drag surface.
    if ([item, ...item.querySelectorAll('button,[role=button],[data-action]')].some(
        control => captionRole(control) !== -1)) return {};
    if (item.matches('button,a,input,select,textarea,[role=button],[tabindex]') &&
        style.webkitAppRegion !== 'no-drag') return {};
  }
  found.next.reserved = true;
  return found;
}

// Layout is decided by flex order and intrinsic sizes. Only verify the
// finished reservation, including negative margins and clipped tool groups.
function reservationFits(row, host) {
  const band = row.getBoundingClientRect(), slot = host.getBoundingClientRect();
  if (Math.abs(slot.left - band.left) > 0.5 || slot.top < band.top - 0.5 ||
      slot.bottom > band.bottom + 0.5 || slot.right >= band.right) return false;
  for (const item of row.children) {
    if (item === host || !item.getClientRects().length) continue;
    const bounds = item.getBoundingClientRect();
    if (bounds.left < slot.right - 0.5 || bounds.right > band.right + 0.5 ||
        bounds.top < band.top - 0.5 || bounds.bottom > band.bottom + 0.5) return false;
    if (item.scrollWidth > item.clientWidth && getComputedStyle(item).overflowX === 'visible') return false;
  }
  return true;
}

// A split frame has two existing title surfaces. The draggable column
// starts with a brand row, the other with a drag strip and the commands.
// Only the host knows which of the icon callbacks operate on the window.
function splitTitle(root, slot, current, refs) {
  const {heading, strip, close, minimize, mask} = refs ?? {};
  const content = heading?.parentElement, brand = content?.parentElement;
  const tools = strip?.parentElement, group = close?.parentElement;
  const boxes = [slot, ...slot.children];
  if (mask?.parentElement === root) boxes.push(mask);
  for (const pane of slot.children) {
    const top = pane.firstElementChild;
    if (top) boxes.push(top, ...top.children);
  }
  // A framework resolver can lose the icon mapping for one render while
  // retaining the same command strip. Watch only that direct group, without
  // treating its current children as valid window commands.
  const pending = strip && refs?.pendingGroup?.parentElement === strip ? refs.pendingGroup : null;
  const result = {boxes, row:slot, group:group ?? pending};
  if (!brand || !tools || !group || brand === tools || brand.parentElement !== slot ||
      tools.parentElement !== slot || brand.firstElementChild !== content ||
      content.firstElementChild !== heading || tools.firstElementChild !== strip ||
      group.parentElement !== strip || (mask && (mask.parentElement !== root || mask === slot)) ||
      slot.children.length !== 2 ||
      slot.closest('form') || slot.isContentEditable || blockedAbove(slot) ||
      document.fullscreenElement || navigator.windowControlsOverlay?.visible) return result;
  const frame = getComputedStyle(slot);
  if (frame.display !== 'flex' || !['row','row-reverse'].includes(frame.flexDirection) ||
      frame.flexWrap !== 'nowrap' || frame.writingMode !== 'horizontal-tb' ||
      frame.paddingLeft !== '0px' || slot.offsetWidth !== document.documentElement.clientWidth ||
      (mask && !['absolute','fixed'].includes(getComputedStyle(mask).position))) return result;
  for (const pane of [brand, tools]) {
    const css = getComputedStyle(pane);
    if (css.display !== 'flex' || css.flexDirection !== 'column' || css.paddingLeft !== '0px' ||
        css.marginLeft !== '0px' || css.transform !== 'none' || !titleVisible(pane)) return result;
  }
  const reversed = (frame.direction === 'rtl') !== (frame.flexDirection === 'row-reverse');
  const diff = Number(getComputedStyle(brand).order) - Number(getComputedStyle(tools).order);
  const brandFirst = (diff ? diff < 0 : slot.firstElementChild === brand) !== reversed;
  const row = brandFirst ? heading : strip, css = getComputedStyle(row);
  const body = getComputedStyle(content);
  if (getComputedStyle(brand).webkitAppRegion !== 'drag' ||
      getComputedStyle(strip).webkitAppRegion !== 'drag' || getComputedStyle(strip).display !== 'block' ||
      getComputedStyle(group).display !== 'flex' || !titleVisible(row) || blockedAbove(row) ||
      css.paddingLeft !== '0px' || css.marginLeft !== '0px' || css.transform !== 'none' ||
      [...strip.children].some(x => x !== current && x !== group) ||
      (brandFirst && (body.display !== 'block' || body.paddingLeft !== body.paddingRight ||
        getComputedStyle(content.lastElementChild).marginRight !== '0px' || content.clientWidth !== brand.clientWidth ||
        content.children.length !== 2 || getComputedStyle(content.lastElementChild).marginLeft !== '0px' ||
        css.display !== 'flex' || !['row','row-reverse'].includes(css.flexDirection) ||
        css.flexWrap !== 'nowrap' || [...heading.children].some(x => x !== current &&
          (!x.matches('img') || Math.abs(Number(getComputedStyle(x).order)) >= flexLimit))))) return result;
  const set = commandSet(group, [close, minimize], true);
  if (!set || set.buttons.some(b => b.isContentEditable || getComputedStyle(b).webkitAppRegion !== 'no-drag' ||
      b.querySelector('a,button,input,select,textarea,iframe,[role=button],[tabindex],[contenteditable],[onclick]')))
    return result;
  const reverse = (css.direction === 'rtl') !== (css.flexDirection === 'row-reverse');
  return {boxes, row, group, next:{...set, split:true, stripOnly:!brandFirst,
    gutter:brandFirst ? body.paddingLeft : null, covered:!!mask && titleVisible(mask),
    order:String(reverse ? flexLimit : -flexLimit)}};
}

// A renderer can reveal a whole title without another mutation or resize.
// Prepare the row while a fade is still transparent so its first visible
// frame already contains the lamps. Static hidden titles remain untouched.
function titleVisible(element) {
  if (element.checkVisibility({visibilityProperty:true, opacityProperty:true})) return true;
  if (!element.checkVisibility({visibilityProperty:true})) return false;
  let fading = false;
  for (let item = element; item; item = parentOf(item)) {
    if (getComputedStyle(item).opacity !== '0') continue;
    if (!item.getAnimations().some(animation => {
      const effect = animation.effect;
      return animation.playState === 'running' && effect?.target === item && !effect.pseudoElement &&
        effect.getKeyframes().some(frame => Number(frame.opacity) > 0);
    })) return false;
    fading = true;
  }
  return fading;
}

// A frameless dialog can have a block header with a single, independent
// close link. The renderer must identify the actual title and supply its
// command. Neither an icon nor a link target establishes window ownership.
function dialogControls(slot, row, current, resolve, path) {
  if (document.fullscreenElement || navigator.windowControlsOverlay?.visible ||
      blockedAbove(slot) || row.closest('form') || row.isContentEditable ||
      !titleVisible(row) ||
      !CSS.supports('grid-template-columns', 'subgrid')) return;
  const refs = resolve(row);
  if (refs?.header !== row || typeof refs.requestClose !== 'function') return;
  const {close, heading, requestClose} = refs;
  const children = [...row.children].filter(x => x !== current);
  if (children.length !== (heading ? 2 : 1) || children.at(-1) !== close ||
      !close?.matches('a:not([target],[download],[ping],[onclick],[aria-hidden=true])') ||
      !/^(?:#|javascript:\s*(?:;|void\s*\(?0\)?;?)?)?$/i.test(close.getAttribute('href') ?? '') ||
      close.childElementCount !== 1 || !close.firstElementChild.matches('i:empty,span:empty') ||
      close.firstElementChild.matches('[tabindex],[role=button],[contenteditable],[onclick]') ||
      (heading && (heading !== children[0] || !heading.matches('h2') ||
                   heading.childElementCount || getComputedStyle(heading).textAlign !== 'center')) ||
      [row, slot, close].some(e => [...e.childNodes].some(n => n.nodeType === 3 && n.textContent.trim()))) return;
  const width = document.documentElement.clientWidth;
  const outer = getComputedStyle(slot), title = getComputedStyle(row), action = getComputedStyle(close);
  const gutter = outer.getPropertyValue('--dialog-padding-x').trim();
  if (!width || outer.position !== 'relative' || outer.boxSizing !== 'border-box' ||
      !/^[1-9]\d*px$/.test(gutter) || outer.paddingLeft !== gutter || outer.paddingRight !== gutter ||
      title.webkitAppRegion !== 'drag' || action.webkitAppRegion !== 'no-drag' ||
      action.position !== 'absolute' || title.direction !== outer.direction ||
      slot.childElementCount < 2 || slot.childElementCount > 3) return;
  for (const item of [row, ...path]) {
    const s = getComputedStyle(item);
    if (s.display !== 'block' || s.writingMode !== 'horizontal-tb' || s.cssFloat !== 'none' ||
        s.transform !== 'none' || s.translate !== 'none' || s.scale !== 'none' ||
        s.rotate !== 'none' || s.clipPath !== 'none' || s.marginLeft !== '0px' || s.marginRight !== '0px' ||
        s.marginTop !== '0px' || s.paddingTop !== '0px' || s.borderLeftWidth !== '0px' ||
        s.borderRightWidth !== '0px' || s.borderTopWidth !== '0px' ||
        (item !== slot && (s.position !== 'static' || s.paddingLeft !== '0px' || s.paddingRight !== '0px')) ||
        (item !== row && item.clientWidth !== width) ||
        (item !== row && item !== slot && item !== document.documentElement && item.firstElementChild !== path[path.indexOf(item)-1])) return;
  }
  if (['left','right','top','bottom'].some(k => slot.computedStyleMap().get(k).toString() !== 'auto') ||
      [...slot.children].slice(1).some(item => {
        const s = getComputedStyle(item);
        return s.order !== '0' || !['static','relative'].includes(s.position) || !['block','flex','grid'].includes(s.display) ||
          s.cssFloat !== 'none' || s.margin !== '0px';
      })) return;
  return {group:close, buttons:[close], roles:[0], dialog:requestClose, gutter:parseFloat(gutter),
          order:outer.direction === 'rtl' ? '1' : '-1'};
}

// Convert the original symmetric padding into the two outer grid tracks.
// The heading and the body keep the original content width. No overlay,
// coordinate computation or extra title row is needed.
function dialogStyles(marker) {
  const host = lights + marker + '[data-dialog-order]';
  const header = ':has(> ' + host + ')';
  const slot = ':has(> :first-child > ' + host + ')';
  return slot + '{display:grid!important;padding-inline:0!important;align-content:start!important;' +
      'grid-template-columns:var(--dialog-padding-x) minmax(0,1fr) var(--dialog-padding-x)!important}' +
    slot + ' > :not(:first-child){grid-column:2!important}' +
    header + '{display:grid!important;grid-column:1/-1!important;grid-template-columns:subgrid!important}' +
    header + ' > h2{grid-area:1/2!important}' +
    host + '{grid-row:1!important;justify-self:left!important;align-self:center!important;padding:0 0 0 clamp(0px,calc(var(--dialog-padding-x) - 20px),8px)!important}' +
    host + '[data-dialog-order="-1"]{grid-column:1!important}' +
    host + '[data-dialog-order="1"]{grid-column:3!important}';
}

function controls(row) {
  if (row.matches(gridTitle)) return gridControls(row);
  const groups = row.querySelectorAll(groupSelector);
  const direct = row.hasAttribute('data-window-titlebar');
  // Flat toolbars share their row with unrelated actions. Only direct,
  // explicitly declared window buttons may be suppressed individually.
  const flat = direct && !groups.length;
  const group = flat ? row : groups[0];
  if (!group || groups.length > 1 || group.classList.contains('wco-enabled') ||
      (!flat && [...group.childNodes].some(n => n.nodeType === 3 && n.textContent.trim()))) return;
  if (direct) {
    if (!flat && (group.parentElement !== row || !group.hasAttribute('data-window-controls') ||
        row.querySelector(':scope > [data-window-action]'))) return;
  } else if (!group.matches(':is(.titlebar-left,.titlebar-right) > .window-controls-container') ||
             group.parentElement.parentElement !== row || group.children.length !== actions.length) return;
  const roles = [];
  const buttons = [];
  for (const [index, [name]] of actions.entries()) {
    const selector = direct ? 'button[type=button][data-window-action="' + commandNames[index] + '"]'
                            : '.window-icon.' + name;
    const button = group.querySelector(':scope > ' + selector);
    if (!button) continue;
    if ((button.children.length && (!direct || !iconOnly(button))) ||
        !button.matches('div, button[type=button]') || button.isContentEditable)
      return;
    roles.push(index);
    buttons.push(button);
  }
  if (roles[0] !== 0 || new Set(buttons).size !== buttons.length ||
      buttons.length !== (flat ? row.querySelectorAll('[data-window-action]').length : group.children.length)) return;
  return { group, buttons, roles, declared:direct, flat };
}

// The desktop workbench uses a vertical SplitView for its top-level rows.
// Accept only its first full-width pane, never a nested editor's split pane.
const workbenchPath = [
  '.monaco-workbench', '.monaco-grid-view', '.monaco-grid-branch-node',
  '.monaco-split-view2.vertical', '.monaco-scrollable-element',
  '.split-view-container', '.split-view-view:first-child'
];

function isTopPane(slot, title, row) {
  if (!title.matches('.part.titlebar') || !row.matches('.titlebar-container') ||
      !slot.classList.contains('visible') || slot.firstElementChild !== title) return false;
  let node = slot;
  for (let i = workbenchPath.length - 1; i >= 0; --i) {
    if (!node?.matches(workbenchPath[i])) return false;
    node = node.parentElement;
  }
  if (node !== slot.ownerDocument.body) return false;
  const css = slot.computedStyleMap?.();
  return css?.get('top')?.value === 0 && css.get('width')?.toString() === '100%' &&
    ['left','right','margin-right'].every(name =>
      css.get(name)?.toString() === 'auto' || css.get(name)?.value === 0);
}

// A host may import this before the workbench is constructed. Follow only
// the direct parent-child chain. Document and editor subtrees are not watched.
export function installWorkbenchTitleLayout() {
  if (window !== window.top || !document.body) throw Error('Expected the top-level workbench document');
  let slot, binding, disposed = false;
  const candidates = new Map(), levels = new Map();
  const classes = {attributes:true, attributeFilter:['class'], attributeOldValue:true};
  const branches = new MutationObserver(recheck);
  function recheck(records) {
    let changed = false, interrupted = false;
    for (const record of records) {
      if (record.type === 'childList') {
        changed = true;
        if (!slot) continue;
        const selector = levels.get(record.target);
        // Short-lived competing roots may be gone when we inspect the
        // live tree. In the last split only a pane ahead of us matters.
        if ([...record.removedNodes].some(node => node.contains(slot) ||
            (node.nodeType === 1 && selector && (selector.endsWith(':first-child') ?
              record.nextSibling === slot : node.matches(selector))))) interrupted = true;
        continue;
      }
      const candidate = candidates.get(record.target);
      if (!candidate) continue;
      const {selector, match} = candidate;
      if (match !== record.target.matches(selector)) changed = true;
      // A split can lose its vertical role or briefly gain a second
      // matching sibling and return before the next mutation callback.
      // Only the first split pane can ever be the title.
      if (!slot || (selector.endsWith(':first-child') && record.target.previousElementSibling)) continue;
      const tokens = (record.oldValue || '').split(/[\t\n\f\r ]+/);
      const previous = selector.split(':')[0].slice(1).split('.').every(name => tokens.includes(name));
      if (previous !== match) interrupted = true;
    }
    if (changed || interrupted) connect(interrupted);
  }
  function syncPath() { recheck(branches.takeRecords()); }
  function connect(interrupted = false) {
    if (disposed) return;
    branches.disconnect();
    candidates.clear();
    levels.clear();
    branches.observe(document.documentElement, {childList:true});
    let parent = document.body;
    for (const selector of workbenchPath) {
      if (!parent) break;
      levels.set(parent, selector);
      // A split can be inserted first and acquire its role in a later
      // renderer task. Only direct candidates can change this path.
      branches.observe(parent, candidates.has(parent) ? {...classes, childList:true} : {childList:true});
      const next = [];
      for (const child of parent.children) {
        const match = child.matches(selector);
        candidates.set(child, {selector, match});
        branches.observe(child, classes);
        if (match) next.push(child);
      }
      parent = next.length === 1 ? next[0] : null;
    }
    if (parent === slot && !interrupted) return;
    binding?.dispose();
    binding = undefined;
    slot = parent;
    if (!disposed && slot) binding = installPrimary(slot, {}, syncPath);
  }
  function dispose() {
    disposed = true;
    branches.disconnect();
    candidates.clear();
    levels.clear();
    binding?.dispose();
    binding = slot = undefined;
  }
  try { connect(); } catch (error) { dispose(); throw error; }
  return {dispose, refresh() { connect(); binding?.refresh(); }};
}

// The opener constructs the auxiliary workbench DOM in its own realm.
// Only accept the framework's direct application container in an owned
// top-level document. Do not install scripts into that document.
export function installAuxiliaryWorkbenchTitleLayout(slot) {
  const view = slot?.ownerDocument?.defaultView;
  if (window !== window.top || !(slot instanceof HTMLElement) || !slot.isConnected ||
      !view || view === window || view !== view.top || view.opener !== window ||
      slot.parentElement !== view.document.body || !slot.matches('div[role=application]') ||
      owners.has(slot)) throw Error('Expected an owned auxiliary workbench root');
  return followAuxiliaryWorkbench(view, slot);
}

// A workbench can attach the role after inserting its root. The explicit
// host API stays with its original element. The launcher follows the
// unique application root in this document across replacements.
function followAuxiliaryWorkbench(view, fixed, onDispose) {
  const doc = view.document;
  let slot, binding, disposed = false;
  const observer = new MutationObserver(connect);
  const role = {attributes:true, attributeFilter:['role'], attributeOldValue:true};
  function syncPath() {
    const records = observer.takeRecords();
    if (records.length) connect(records);
  }
  function connect(records = []) {
    if (disposed) return;
    observer.disconnect();
    observer.observe(doc, {childList:true});
    if (doc.documentElement) observer.observe(doc.documentElement, {childList:true});
    const body = doc.body;
    let next;
    if (body) {
      observer.observe(body, {childList:true});
      for (const child of body.children) {
        if (child.localName !== 'div') continue;
        observer.observe(child, role);
        if (child.matches('div[role=application]')) next = next === undefined ? child : null;
      }
    }
    if (!(next instanceof HTMLElement) || (fixed && fixed !== next)) next = undefined;
    // A removal and return in one task still ends the old gesture. Ignore
    // unrelated siblings and redundant role writes by the renderer.
    const interrupted = slot && records.some(record => record.type === 'attributes' ?
      (record.target === slot) !== (record.oldValue === 'application') :
      [...record.removedNodes].some(node => node.contains(slot) || node.matches?.('div[role=application]')));
    if (slot === next && !interrupted) return;
    binding?.dispose();
    binding = undefined;
    slot = next;
    if (!disposed && slot && !owners.has(slot)) binding = bindTitleLayout(slot, {}, view, syncPath);
  }
  function dispose() {
    if (disposed) return;
    disposed = true;
    observer.disconnect();
    view.removeEventListener('pagehide', dispose);
    onDispose?.();
    binding?.dispose();
    slot = binding = undefined;
  }
  view.addEventListener('pagehide', dispose, {once:true});
  try { connect(); } catch (error) { dispose(); throw error; }
  return {dispose, refresh() { syncPath(); binding?.refresh(); }};
}

// Reserve both ends of the supported flex order range. A constructed
// stylesheet can reorder siblings without a mutation or resize event.
const flexLimit = 99999;
// A full-width title can retract vertically within its own clipping surface.
// Reject horizontal movement, scaling, perspective and rotation.
function verticalSlide(transform) {
  const m = new DOMMatrixReadOnly(transform);
  return m.is2D && m.a === 1 && m.b === 0 && m.c === 0 && m.d === 1 && m.e === 0 && m.f <= 0;
}
// WebView2 rounds a fractional viewport and its full-width body
// independently. Accept the body's measurement only when they differ
// by one CSS pixel. This never sizes or positions the title.
function fullWidth(element, width = element.ownerDocument.documentElement.clientWidth) {
  const actual = element.clientWidth;
  return actual === width || (width > 0 && Math.abs(width - actual) === 1 &&
    actual === element.ownerDocument.body?.clientWidth);
}

function arrangement(slot, title, row, current, mapped, path) {
  const document = slot.ownerDocument;
  const view = document.defaultView;
  if (!view || !row || !slot.isConnected || !titleVisible(row) ||
      document.fullscreenElement || blockedAbove(slot) || view.navigator.windowControlsOverlay?.visible) return;
  // Width is only an eligibility check. The original layout owns placement.
  const width = document.documentElement.clientWidth;
  if (!width) return;
  const containers = new Set([title, row, ...path]);
  const grid = mapped === 'drag-grid' || (!mapped && row === title && row.matches(gridTitle));
  for (const element of containers) {
    const style = getComputedStyle(element);
    // Named slots normally have no box. Their assigned elements can still
    // be offset by a wrapper in a different shadow tree.
    if (style.display === 'contents' && element !== row && element !== title) continue;
    if (!fullWidth(element, width) || style.clipPath !== 'none' ||
        style.borderLeftWidth !== '0px' || style.marginTop !== '0px' ||
        (style.transform !== 'none' && !(mapped === 'sliding' && title === row && element === row &&
          verticalSlide(style.transform))) || style.translate !== 'none' || style.rotate !== 'none' ||
        style.scale !== 'none' || (style.position === 'relative' &&
          [style.left, style.right, style.top, style.bottom].some(v => v !== 'auto' && v !== '0px')) ||
        style.writingMode !== 'horizontal-tb' ||
        (style.paddingLeft !== '0px' && !(mapped && element === row && (mapped === 'tabs' ||
          (style.boxSizing === 'border-box' && style.paddingLeft === style.paddingRight)))) ||
        style.marginLeft !== '0px' || style.position === 'sticky') return;
    if (mapped === 'sliding' && (element === title || element === row) &&
        style.position === 'absolute' && ['left','right'].every(side => {
          const inset = element.computedStyleMap().get(side);
          return inset.toString() === 'auto' || inset.value === 0;
        })) continue;
    if (style.position === 'absolute' && (element !== slot || mapped || !isTopPane(slot, title, row))) return;
    if (style.position === 'fixed') {
      // A full-width pinned grid or drag row can still be offset, even
      // when its clientWidth never changes. Check the original constraints.
      // A fixed player root may rely on its static position with auto
      // insets. Only accept a flush, full-width surface.
      if (mapped === 'sliding' && title === row && element === slot &&
          style.left === '0px' && style.top === '0px' && style.marginRight === '0px') continue;
      const css = element.computedStyleMap?.();
      if (!(mapped === 'sliding' && element === slot) && ((!grid && mapped !== 'drag-row' && mapped !== 'drag-flex') || element !== row) ||
          !css ||
          ['left','right','top','margin-top','margin-right'].some(name => css.get(name)?.value !== 0)) return;
    }
  }
  if (grid) return gridArrangement(row, current, mapped === 'drag-grid');
  const style = getComputedStyle(row);
  if (style.display !== 'flex' || !['row', 'row-reverse'].includes(style.flexDirection) ||
      style.flexWrap !== 'nowrap' || row.closest('[inert]')) return;
  const reverse = (style.direction === 'rtl') !== (style.flexDirection === 'row-reverse');
  // WebView2 can serialize flex-start/end as flow-start/end.
  const justify = style.justifyContent.replace(/^flow-/, 'flex-');
  // A compact workbench can pin all remaining tools to the trailing edge.
  // Logical start/end follow direction, flex-start/end also follow reversal.
  // Let the strip absorb slack without changing the host's alignment rule.
  const align = justify.replace(/^(safe|unsafe) /, '').replace(/^flow-/, 'flex-');
  const simple = !mapped || mapped === true || mapped === 'drag-row' || mapped === 'drag-flex';
  const leftAligned = simple && ['left', style.direction === 'rtl' ? 'end' : 'start',
    reverse ? 'flex-end' : 'flex-start'].includes(align);
  const compact = simple && !row.hasAttribute('data-window-titlebar') &&
    (['center','space-around','space-evenly','right',style.direction === 'rtl' ? 'start' : 'end'].includes(align) ||
     align === (reverse ? 'flex-start' : 'flex-end') || (reverse && align === 'normal'));
  if (!compact && !leftAligned && !row.hasAttribute('data-window-titlebar') &&
      !['left', 'space-between', reverse ? 'flex-end' : 'flex-start'].includes(justify) &&
      !(justify === 'normal' && !reverse) &&
      !(mapped && ['flex-end','flex-start','normal'].includes(justify))) return;
  let edge = 0;
  // Generated content participates in the same flex ordering as the
  // menu and tabs, but does not appear in Element.children.
  for (const pseudo of ['::before', '::after']) {
    const css = getComputedStyle(row, pseudo);
    if (css.content === 'none' || css.content === 'normal' || css.display === 'none' ||
        css.position === 'absolute' || css.position === 'fixed') continue;
    const order = Number(css.order);
    if (Math.abs(order) >= flexLimit) return;
    edge = reverse ? Math.max(edge, order) : Math.min(edge, order);
  }
  for (const item of row.children) {
    if (item === current) continue;
    const css = getComputedStyle(item);
    if (mapped === 'sliding' && ['absolute','fixed'].includes(css.position)) continue;
    if (css.position === 'absolute' && item.matches('.titlebar-drag-region,.resizer')) continue;
    if ((!mapped && !row.hasAttribute('data-window-titlebar') &&
        !item.matches('.titlebar-left,.titlebar-center,.titlebar-right')) ||
        ['absolute','fixed'].includes(css.position) || Math.abs(Number(css.order)) >= flexLimit) return;
    edge = reverse ? Math.max(edge, Number(css.order)) : Math.min(edge, Number(css.order));
  }
  // Keep the neighbouring order for press cancellation even when the
  // lights already occupy the correct end and require no style write.
  return {order:String(reverse ? flexLimit : -flexLimit), edge, compact};
}

function unavailable(button, group) {
  return button.matches(':disabled,[disabled]') || (button !== group && button.inert) ||
    !!button.closest('[aria-disabled="true" i]') ||
    blockedAbove(group.parentElement, '[inert],.fullscreen,[aria-disabled="true" i]') ||
    getComputedStyle(button).pointerEvents === 'none';
}

// Cancel page zoom only. The browser still applies the monitor DPI and
// the original business rail keeps the user's selected page scale.
function scaleLights(active, factor) {
  if (active.zoomFactor === factor) return;
  active.cancelPress();
  active.zoomFactor = factor;
  active.host.style.zoom = Number.isFinite(factor) && factor > 0 && factor !== 1 ?
    String(1 / factor) : '';
}

// offsetWidth belongs to the lamp's own CSS zoom context. Compare sizes
// in the parent layout units, leaving placement to Grid or Flex.
function lightsFit(host) {
  const height = host.clientHeight;
  return height > 0 && [...host.shadowRoot.children].every(key =>
    key.hidden || (key.offsetHeight > 0 && key.offsetHeight <= height));
}

function lightWidth(host) {
  return host.offsetWidth * (Number(host.style.zoom) || 1);
}

function createLights(target, order, invoke) {
  const owner = target.group.ownerDocument;
  const host = document.createElement(lights);
  // Create in the opener like the other controls. Adopt before attaching
  // the shadow sheet, which must belong to the destination document.
  if (host.ownerDocument !== owner) owner.adoptNode(host);
  const root = host.attachShadow({mode: 'open'});
  const style = new owner.defaultView.CSSStyleSheet();
  style.replaceSync(`
    :host { display:flex; flex:none; align-self:stretch; align-items:center; direction:ltr;
            gap:0; padding-inline:8px 4px; z-index:3000; -webkit-app-region:no-drag }
    :host([hidden]) { display:none }
    button { appearance:none; display:grid; place-items:center; padding:0; border:0; margin:0;
             flex:none; width:20px; height:20px; min-height:0; max-height:100%; container-type:size;
             background:transparent; -webkit-app-region:no-drag }
    button::before { content:""; display:block; width:12px; height:12px; border-radius:50%;
                     background:var(--color); pointer-events:none }
    @supports (height:1cqh) {
      button::before { width:min(12px,100cqh); height:min(12px,100cqh) }
    }
    button:disabled::before { background:#969696 }
    :host([data-inactive]) button:enabled::before { background-color:#b5b5b5 }
    button:enabled:is(:hover,:active)::before { background-image:linear-gradient(#4c3f31,#4c3f31),linear-gradient(#4c3f31,#4c3f31);
      background-position:center; background-size:7px 1.4px,var(--wc-cross,1.4px 7px); background-repeat:no-repeat; }
    @supports (height:1cqh) {
      button:enabled:is(:hover,:active)::before { background-size:min(7px,58cqh) min(1.4px,12cqh),var(--wc-cross,min(1.4px,12cqh) min(7px,58cqh)) }
    }
    button[data-role="0"]::before { transform:rotate(45deg) }
    button[data-role="1"] { --wc-cross:0 0 }
    button:active:enabled { filter:brightness(.8) }
    button:focus-visible::before { outline:2px solid Highlight; outline-offset:2px }
  `);
  root.adoptedStyleSheets = [style];
  host.style.order = order;
  // A declared flex row may hide every other item, including its spacer.
  // In that case space-between falls back to flex-start (right in RTL).
  // Auto margins consume spare space after flex growth, before justification.
  if (target.wholeRow || target.declared || target.stripOnly) host.style.marginRight = 'auto';
  if (target.rail) {
    host.style.paddingRight = '0';
    host.style.marginRight = 'auto';
  } else if (target.stripOnly) {
    host.style.width = 'fit-content';
    host.style.height = '100%';
  } else if (target.split) host.dataset.brandTitle = '';
  if (target.grid) host.dataset.gridOrder = order;
  host.addEventListener('dblclick', e => e.stopPropagation());
  // This header implements dragging through bubbling pointer events.
  if (target.direct)
    for (const name of ['pointerdown','pointermove','pointerup'])
      host.addEventListener(name, event => event.stopPropagation());
  // Chromium can still send a trusted click after a modal round trip or
  // after the same command was disabled and re-enabled during a press.
  // Keep the gesture separate from the button's current enabled state.
  const presses = new Map();
  const listeners = new owner.defaultView.AbortController();
  const watch = {capture:true, signal:listeners.signal};
  function cancelPress() {
    for (const press of presses.values()) press.expired = true;
  }
  function begin(event) {
    const keyboard = event.type === 'keydown';
    if (keyboard ? (event.repeat || ![' ', 'Enter'].includes(event.key)) :
        (event.button !== 0 || !event.isPrimary)) return;
    presses.set(keyboard, {key:event.target, expired:false});
  }
  function accept(event) {
    // Element.click() and accessibility activation need no pointer sequence.
    const keyboard = !event.detail && !event.pointerType;
    if (keyboard && !event.isTrusted) return true;
    const press = presses.get(keyboard);
    if (!press) return true;
    presses.delete(keyboard);
    return !press.expired && press.key === event.target;
  }
  root.addEventListener('pointerdown', begin, watch);
  root.addEventListener('keydown', begin, watch);
  root.addEventListener('pointercancel', cancelPress, watch);
  root.addEventListener('focusout', () => {
    const key = presses.get(true);
    if (key) key.expired = true;
  }, watch);
  function activation() { host.toggleAttribute('data-inactive', !owner.hasFocus()); }
  activation();
  owner.defaultView.addEventListener('focus', activation, {signal:listeners.signal});
  owner.defaultView.addEventListener('blur', () => { activation(); cancelPress(); }, {signal:listeners.signal});
  owner.defaultView.addEventListener('keydown', event => {
    if (event.key === 'Escape') cancelPress();
  }, watch);
  root.addEventListener('click', event => {
    event.stopPropagation();
    invoke(host, event);
  }, {signal:listeners.signal});
  return {...target, host, keys:[], buttons:[], roles:[], suppressed:[], cancelPress, accept,
    get pressed() { return presses.size > 0; },
    disconnect: () => listeners.abort()};
}

// Keep a key only while its role and original button both remain the same.
// The command group stays inert during the handoff. Remove obsolete keys
// before inserting new ones so retained keys never lose focus or their parent.
function reconcileKeys(active, next) {
  if (next.buttons.length === active.buttons.length &&
      next.buttons.every((b, i) => b === active.buttons[i] && next.roles[i] === active.roles[i])) return;
  // A retained key can slide into a different slot when a sibling disappears.
  // Retain focus, but never dispatch the gesture started on the old layout.
  active.cancelPress();
  const root = active.host.shadowRoot;
  const keys = next.roles.map((role, i) => {
    const old = active.roles.indexOf(role);
    if (old >= 0 && active.buttons[old] === next.buttons[i]) return active.keys[old];
    // Auxiliary workbenches require the opener's DOM constructors. Inserting
    // the key in the shadow root adopts it into the target document.
    const key = document.createElement('button');
    key.type = 'button';
    key.dataset.role = String(role);
    key.style.setProperty('--color', actions[role][2]);
    return key;
  });
  for (const key of active.keys) if (!keys.includes(key)) key.remove();
  keys.forEach((key, i) => {
    if (root.children[i] !== key) root.insertBefore(key, root.children[i] ?? null);
  });
  active.keys = keys;
  active.buttons = next.buttons;
  active.roles = next.roles;
}

// Construct hidden so even an owned WebView cannot display native buttons
// between creation and its first synchronous title render.
export function createTauriTitleWindow(WebviewWindow, label, options = {}) {
  return new WebviewWindow(label, {...options, visible:false, decorations:false});
}

// The opener's WebviewWindow is a different JS object from the child's.
// Release only after the host confirms this exact document's first title
// commit. A tauri://created event alone does not establish layout readiness.
export function prepareTauriTitleWindow(WebviewWindow, label, options = {}) {
  const win = createTauriTitleWindow(WebviewWindow, label, options);
  const undo = [];
  let pending = true, show = options.visible !== false;
  function release() {
    if (!pending) return false;
    pending = false;
    for (const restore of undo.reverse()) restore();
    return true;
  }
  try {
    for (const name of ['show','minimize','unminimize','setDecorations','setFullscreen']) {
      if (typeof win[name] !== 'function') continue;
      wrapInstance(win, name, original => async function(...args) {
        if (pending) throw new Error('Tauri child title is not ready for ' + name);
        return original.apply(win, args);
      }, undo);
    }
    wrapInstance(win, 'hide', original => function(...args) {
      if (!pending) return original.apply(win, args);
      show = false;
      return Promise.resolve();
    }, undo);
  } catch (error) {
    release();
    throw error;
  }
  return {win, dispose:release, async ready() {
    if (!release()) return false;
    if (show) await win.show();
    return true;
  }};
}

// Dispose before replacing the stable slot. The title itself may be rebuilt.
export function installTitleLayout(slot, options = {}) {
  if (options.renderer && options.win) return installTauriDragTitle(slot, options);
  if (options.renderer) return installElectronTitle(options.renderer, typeof slot === 'function' ? slot : () => slot, options);
  return installPrimary(slot, options);
}

// Create once, outside render, so the window is guarded even while React
// is waiting for data. The hook belongs to the component that renders the
// caption itself. A speculative render must never change a live command.
export function createReactTitleLayout(React, options = {}) {
  const {useRef, useLayoutEffect} = React ?? {};
  const {resolveButtons = declaredWindowButtons} = options;
  if (typeof useRef !== 'function' || typeof useLayoutEffect !== 'function' ||
      typeof resolveButtons !== 'function') throw TypeError('Expected React layout hooks and a title resolver');
  const mounted = new Map();
  let disposed = false;
  function unique() {
    if (mounted.size !== 1) return;
    return mounted.keys().next().value;
  }
  // The bridge only reads committed refs. Rendering, Suspense and aborted
  // transitions never publish new refs until React finishes its mutations.
  const renderer = {render() {}};
  const config = {...options, renderer, methods:['render'], kind:'drag',
    resolveButtons(row) {
      const slot = unique();
      if (slot?.current === row.parentElement) return mounted.get(slot)(row);
    }};
  const layout = installTitleLayout(() => unique()?.current, config);
  function useTitle(resolve = resolveButtons) {
    const slot = useRef(null);
    useLayoutEffect(() => () => {
      if (mounted.delete(slot) && !disposed) renderer.render();
    }, [slot]);
    useLayoutEffect(() => {
      if (disposed) return;
      if (typeof resolve !== 'function') throw TypeError('Expected a title resolver');
      mounted.set(slot, resolve);
      // Invalidate a press even if the commit only replaced a React event.
      renderer.render();
    });
    return slot;
  }
  return {useTitle, ready:layout.ready,
    refresh() { if (!disposed) renderer.render(); },
    dispose() {
      if (disposed) return;
      disposed = true;
      mounted.clear();
      layout.dispose();
    }};
}

// Hidden, undecorated main and owned WebViews use this same synchronous
// render boundary. No title observers are needed when the host owns commits.
const tauriCommit = Symbol('Tauri title commit');
const dragHosts = new WeakSet();
export function installTauriDragTitle(slot, {resolveButtons = declaredWindowButtons, renderer, win,
    webview = typeof win?.setZoom === 'function' ? win : null, zoomFactor = 1,
    decorated = false, fullscreen = false, methods = ['render','refresh','applyTheme','layout']
      .filter(name => typeof renderer?.[name] === 'function')}) {
  if (typeof resolveButtons !== 'function' || typeof win?.show !== 'function' ||
      !Array.isArray(methods) || !methods.length || !renderer ||
      methods.some(name => typeof name !== 'string' || name === 'constructor' || name === '__proto__' ||
        typeof renderer[name] !== 'function') || dragHosts.has(renderer) || dragHosts.has(win))
    throw new TypeError('Expected an unbound title renderer and Tauri window');
  if (!Number.isFinite(zoomFactor) || zoomFactor <= 0 || (webview &&
      (typeof webview.setZoom !== 'function' || webview === renderer || dragHosts.has(webview))))
    throw new TypeError('Expected an unbound Webview and a positive zoom factor');
  const locate = typeof slot === 'function' ? slot : () => slot;
  let disposed = false, rendering = false, enteringNative = false, current, binding;
  function release() {
    const previous = binding;
    binding = current = undefined;
    previous?.dispose();
  }
  function sync(switchFrame = false) {
    if (disposed) return;
    const next = locate();
    if (disposed) return;
    if (!next?.isConnected) return release();
    if (next !== current) {
      release();
      if (disposed) return;
      binding = installPrimary(next, {resolveButtons, splitFamily:renderer, [tauriCommit]:true, getZoomFactor:() => zoomFactor});
      current = next;
      switchFrame = true;
    }
    if (switchFrame) binding.suspend(enteringNative || decorated || fullscreen);
    else binding.refresh();
  }
  // One title owner per WebView. The native adapter (301) keeps the
  // application menu intact while the dedicated DOM slot is suspended.
  let pending;
  function enqueue(operation) {
    if (disposed || rendering) return Promise.reject(new Error('Inactive or rendering title'));
    const start = () => {
      if (disposed) throw new Error('Title already disposed');
      return operation();
    };
    // Start the first request synchronously, before a second click can use
    // a stale key. Keep the caller's rejection separate from the queue.
    const result = pending ? pending.then(start) : start();
    const tail = result.then(finish, finish);
    function finish() { if (pending === tail) pending = undefined; }
    pending = tail;
    return result;
  }
  function changeFrame(method, name, args) {
    return enqueue(async () => {
      const value = args[0];
      if (typeof value !== 'boolean') throw new TypeError('Expected a boolean frame state');
      binding?.cancelPress();
      enteringNative = value;
      try {
        if (value) binding?.suspend(true);
        const result = await method.apply(win, args);
        if (name === 'setDecorations') decorated = value;
        else fullscreen = value;
        return result;
      } finally {
        // A rejected IPC must restore the last confirmed presentation.
        enteringNative = false;
        sync(true);
      }
    });
  }
  function commit(method, args) {
    if (disposed) throw new Error('Inactive title commit');
    if (rendering) return method.apply(renderer, args);
    rendering = true;
    binding?.cancelPress();
    try {
      const result = method.apply(renderer, args);
      if (typeof result?.then === 'function') throw new TypeError('Commit title changes synchronously');
      return result;
    } finally {
      try { sync(); }
      finally { rendering = false; }
    }
  }
  async function present(method, name, args) {
    if (disposed || rendering) throw new Error('Cannot show during title commit');
    sync();
    // Tao can call ShowWindow(SW_MINIMIZE/SW_RESTORE) even while hidden.
    // A retained title on a collapsed WebView must still allow restoration.
    if (!decorated && !fullscreen && !binding?.ready(name === 'unminimize'))
      throw new Error('Tauri drag title is not ready for ' + name);
    return method.apply(win, args);
  }
  // Shadow inherited methods only on the two supplied instances. On release
  // preserve any later replacement installed by the host.
  const undo = [];
  function intercept(target, name, fn) {
    const prior = Object.getOwnPropertyDescriptor(target, name);
    Object.defineProperty(target, name, {configurable:true, writable:true,
      enumerable:prior?.enumerable ?? false, value:fn});
    dragHosts.add(target);
    undo.push(() => {
      dragHosts.delete(target);
      if (Object.getOwnPropertyDescriptor(target, name)?.value !== fn) return;
      if (prior) Object.defineProperty(target, name, prior);
      else delete target[name];
    });
  }
  function dispose() {
    if (disposed) return;
    disposed = true;
    for (const restore of undo.reverse()) restore();
    release();
  }
  try {
    // Nested layout/theme calls belong to the same outer render commit.
    for (const name of new Set(methods)) {
      const method = renderer[name];
      intercept(renderer, name, (...args) => commit(method, args));
    }
    if (webview) {
      const setZoom = webview.setZoom;
      intercept(webview, 'setZoom', (value, ...args) => enqueue(async () => {
        if (!Number.isFinite(value) || value <= 0) throw new TypeError('Expected a positive page scale');
        const prior = zoomFactor;
        binding?.cancelPress();
        zoomFactor = value;
        try {
          sync();
          return await setZoom.call(webview, value, ...args);
        } catch (error) {
          zoomFactor = prior;
          throw error;
        } finally { sync(); }
      }));
    }
    for (const name of ['setDecorations', 'setFullscreen']) {
      const method = win[name];
      if (typeof method === 'function')
        intercept(win, name, (...args) => changeFrame(method, name, args));
    }
    for (const name of ['show', 'minimize', 'unminimize']) {
      const method = win[name];
      if (typeof method === 'function')
        intercept(win, name, (...args) => enqueue(() => present(method, name, args)));
    }
    sync(true);
  } catch (error) { dispose(); throw error; }
  return {dispose, refresh:() => sync(), ready:() => !disposed && !rendering &&
    !enteringNative && !decorated && !fullscreen && !!binding?.ready()};
}

function installPrimary(slot, options, syncPath) {
  if (window !== window.top || !(slot instanceof HTMLElement) || slot.ownerDocument !== document ||
      !slot.isConnected || owners.has(slot)) throw new Error('Expected an unbound top-level title slot');
  return bindTitleLayout(slot, options, window, syncPath);
}

function bindTitleLayout(slot, {getZoomFactor, resolveButtons, resolveTabTitle, resolveDialogTitle, resolveSplitTitle, resolveSlidingTitle, resolveFloatingTitle, splitFamily, kind, [tauriCommit]:committed, [electronCommit]:electron}, view, syncPath) {
  const synchronous = committed || electron;
  const {document, navigator} = view;
  const auxiliary = view !== window;
  const hide = new view.CSSStyleSheet();
  // A replaced title root can be a deep clone of the retiring slot.
  // Keep only its marker across handoff, never its nodes or listeners.
  const family = (synchronous || resolveSplitTitle || resolveSlidingTitle || resolveFloatingTitle || resolveTabTitle) && splitFamily;
  const id = (family && splitFamilies.get(family)) || crypto.randomUUID();
  if (family) splitFamilies.set(family, id);
  const marker = '[' + original + '="' + id + '"]';
  // The original row's position,
  // size, drag target and style declarations remain under host control.
  const gridSelector = committed ? '' : gridTitle;
  const frameMarker = 'data-window-changer-native-' + id;
  let suspended = false, awaitingViewport = false;
  // A native-to-client switch can complete while the WebView is iconic.
  // Park the slot until the first usable layout. No idle resize subscription.
  function resumeClient() {
    if (!awaitingViewport || disposed || suspended) return;
    awaitingViewport = false;
    refresh();
  }
  function cancelResume() {
    if (awaitingViewport) view.removeEventListener('resize', resumeClient);
    awaitingViewport = false;
  }
  hide.replaceSync((committed ? '[' + frameMarker + '] {display:none !important}' : '') +
    marker + ':not(' + lights + ') {display:none !important}' +
    // With RTL + start, auto tracks shrink to their contents at the right.
    // Stretch the original drag track while the lamps own the other one.
    gridSelector + ':has(> ' + lights + marker + '[data-grid-order]) {justify-content:stretch !important}' +
    (resolveDialogTitle ? dialogStyles(marker) : '') +
    (resolveTabTitle || resolveButtons || resolveSlidingTitle || resolveFloatingTitle ? ':has(> ' + lights + marker + ':not([hidden])) {padding-left:0 !important}' : ''));
  // With a live tool group, keep a third track opposite the lamps.
  // In RTL the first auto-placed item occupies the physical right.
  if (committed) {
    for (const order of [1, -1])
      hide.insertRule(':has(> ' + lights + marker + '[data-grid-order="' + order + '"]) > ' +
        ':not([data-tauri-drag-region],[data-window-drag], ' + lights + ') {order:' + (-order) + ' !important}');
  }
  let gridRule;
  function reverseTracks(columns) {
    if (!gridRule) {
      const attr = committed ? '[data-grid-order]' : '[data-grid-order="-1"]';
      const index = hide.insertRule(gridSelector + ':has(> ' + lights + marker + attr + ') {}');
      gridRule = hide.cssRules[index].style;
    }
    if (gridRule.gridTemplateColumns !== columns)
      gridRule.setProperty('grid-template-columns', columns, 'important');
  }
  // Transfer the original content gutter to the body alone. The heading
  // keeps its normal flow and the sibling retains its original inset.
  let bodyRule;
  if (resolveSplitTitle) {
    const brandMarker = marker + '[data-brand-title]';
    hide.insertRule(':has(> ' + lights + brandMarker + ') {justify-content:left !important}');
    hide.insertRule(':has(> :first-child > ' + lights + brandMarker + ') {padding-inline:0 !important}');
    hide.insertRule(':first-child:has(> ' + lights + brandMarker + ') + :last-child {}');
    bodyRule = hide.cssRules[0].style;
  }
  // A document sheet cannot hide controls inside a Web Component. Scope
  // suppression to the same tree as the existing buttons, even after a move.
  let scope;
  function adopt(root) {
    if (scope && scope !== root)
      scope.adoptedStyleSheets = scope.adoptedStyleSheets.filter(s => s !== hide);
    scope = root;
    if (scope && !scope.adoptedStyleSheets.includes(hide)) scope.adoptedStyleSheets.push(hide);
  }
  let active, disposed = false, revision = 0, repairingFocus = false;
  const observedBoxes = new Set();
  const projections = new Set();
  // A same-size move into another root does not signal ResizeObserver.
  // Ignore mutations of unrelated siblings (e.g. document tabs or popups).
  const boundaries = new Map();
  // A stylesheet can reverse a row or hide a command without changing
  // the dimensions of any observed box. Observe only the document head
  // and styles directly owned by the shadow roots on the title path.
  const styleRoots = new Set();
  const styleOptions = {childList:true, subtree:true, characterData:true,
    attributes:true, attributeFilter:['media','disabled','href','rel','type']};
  const isSheet = node => node.localName === 'style' || node.localName === 'link';
  function sheetLoaded(event) {
    if (event.target.matches?.('link[rel~=stylesheet]')) refresh();
  }
  // Height and aspect-ratio media queries can reverse a fixed-height
  // title without resizing a single observed box. Follow the viewport
  // even while unmounted so a wider or taller layout can qualify again.
  function collapsedTitle() {
    const row = (active?.grid || (committed && active?.drag)) && active.host.parentElement;
    return row && active.group.parentElement === row &&
      (!document.documentElement.clientWidth || view.innerHeight < row.clientHeight);
  }
  function viewportChanged() {
    active?.cancelPress();
    refresh();
  }
  function dialogChanged(event) {
    if (event.target.localName === 'dialog' && event.newState === 'open') active?.cancelPress();
  }
  // beforetoggle does not cross a shadow boundary. Follow the same roots
  // as the title styles when the host reparents a component.
  function watchSheets(roots) {
    for (const old of styleRoots) {
      if (roots.has(old)) continue;
      old.removeEventListener('beforetoggle', dialogChanged, true);
      old.removeEventListener('load', sheetLoaded, true);
      old.removeEventListener('error', sheetLoaded, true);
      styleRoots.delete(old);
    }
    for (const root of roots) {
      if (!styleRoots.has(root)) {
        if (root !== document.head) root.addEventListener('beforetoggle', dialogChanged, true);
        root.addEventListener('load', sheetLoaded, true);
        root.addEventListener('error', sheetLoaded, true);
        styleRoots.add(root);
      }
      if (root === document.head) changes.observe(root, styleOptions);
      else for (const child of root.children)
        if (isSheet(child)) changes.observe(child, styleOptions);
    }
  }
  function checkPress(records) {
    // Look at transitions as well as the resulting DOM. Both edges of an
    // enable/disable or remove/restore can occur in a single renderer task.
    if (!active?.pressed) return;
    for (const record of records) {
      if ((active.split && (record.target === slot || record.type === 'attributes')) ||
          (active.sliding && (record.target === slot || record.target === slot.firstElementChild ||
            record.target === active.host.parentElement || record.target === active.group)))
        return active.cancelPress();
      if (active.suppressed.some(item => item.contains(record.target)) || (record.type === 'childList' &&
          [...record.removedNodes].some(node => node.contains(active.host) ||
            active.suppressed.some(item => node.contains(item)))))
        return active.cancelPress();
      // A host or assigned slot can disable the entire title across shadow
      // boundaries. Ignore changes on sibling menu, search and tab buttons.
      if (['inert','aria-disabled','disabled','hidden'].includes(record.attributeName))
        for (let item = active.flat ? active.group : parentOf(active.group); item; item = parentOf(item))
          if (item === record.target) return active.cancelPress();
    }
  }
  function changed(records) {
    checkPress(records);
    if (records.some(record => {
      const node = record.target;
      if (isSheet(node) || node.parentNode?.localName === 'style') return true;
      if (record.type === 'childList' && styleRoots.has(node) &&
          ([...record.addedNodes].some(isSheet) || [...record.removedNodes].some(isSheet))) return true;
      if (document.head?.contains(node)) return false;
      return record.type !== 'childList' || !boundaries.has(node) ||
        [...record.removedNodes].includes(boundaries.get(node));
    })) refresh();
  }
  const changes = synchronous ? null : new MutationObserver(changed);
  const sizes = synchronous ? null : new view.ResizeObserver(refresh);
  const theme = view.matchMedia('(prefers-color-scheme: dark)');
  // A renderer can select a skin or command state with any data attribute.
  // A skin can reorder a direct flex item via any attribute. Keep the
  // narrower filter for nested content, such as the search box.
  const layoutOptions = {attributes:true, childList:true};
  const commandOptions = {...layoutOptions, subtree:true};
  const options = {attributes:true, attributeFilter:['class','style','dir','hidden','inert',
    'aria-disabled','aria-label','aria-hidden','role','disabled','title','type','data-window-titlebar',
    'id','slot','name','form','tabindex','contenteditable','focusable','onclick','data-tauri-drag-region','data-grid-order',
    'data-window-controls','data-window-action','data-dialog-order','href','ping','download','target',original]};

  // inert prevents physical input but not a click on a cached node.
  // Consume one matching click at the stable title slot, before the original
  // handler can dispatch a second one. Never intercept sibling actions.
  let permitted;
  function guardOriginal(event) {
    if (suspended || awaitingViewport) {
      event.preventDefault();
      event.stopImmediatePropagation();
      return;
    }
    if (!active) return;
    // A cloned row can already carry the suppression marker but not the
    // listener. Rebind before classifying its first synchronous click.
    if (!slot.contains(active.group)) refresh();
    const group = active?.group;
    if (!group?.contains(event.target)) return;
    if (event.target === permitted) {
      if (active.direct && permitted.parentElement.matches('a')) event.preventDefault();
      permitted = undefined;
      return;
    }
    // A renderer can insert a tool or repurpose a declared button and use
    // it before mutation delivery. Revalidate before consuming its click.
    if (active.sliding || active.rail) {
      refresh();
      if (!active || !active.suppressed.some(item => item.contains(event.target))) return;
    } else if (active.flat) {
      const button = event.target.closest?.('button');
      if (!button || (!active.suppressed.includes(button) && !button.hasAttribute('data-window-action'))) return;
      refresh();
      if (!active?.suppressed.includes(button)) return;
    } else if (!active.buttons.includes(event.target) ||
        (active.declared && !commandNames.includes(event.target.getAttribute('data-window-action')))) {
      refresh();
      if (active?.group !== group) return;
    }
    event.preventDefault();
    event.stopImmediatePropagation();
  }

  function invoke(host, event) {
    const key = event.target;
    if (disposed || active?.host !== host || !host.isConnected) return;
    // A second workbench root can appear before mutation delivery.
    syncPath?.();
    if (disposed || active?.host !== host) return;
    // Resolve the current command and inspect the application's own CSS
    // even if CSSOM edits produced no mutations. refresh() also consumes
    // pending press interruptions before reconciling button identities.
    refresh();
    if (disposed || active?.host !== host || collapsedTitle() || !active.accept(event) ||
        key.parentNode !== host.shadowRoot || key.disabled || blockedByModal(host) ||
        !key.checkVisibility({visibilityProperty:true, opacityProperty:true})) return;
    const index = active.keys.indexOf(key);
    if (index < 0) return;
    const {group, buttons, dialog} = active, button = buttons[index];
    const target = active.sliding || active.rail ? active.suppressed[index] : active.flat ? button : group;
    if (!target.isConnected || !target.inert || target.getAttribute(original) !== id ||
        unavailable(button, target)) return;
    if (dialog) {
      if (button === group && group.parentElement === host.parentElement) dialog(button);
    } else if (button.parentElement === group || (active.sliding && target.contains(button))) {
      permitted = button;
      try { button.click(); }
      finally { permitted = undefined; }
    }
  }

  function restoreExcept(keep) {
    for (const item of active.suppressed) {
      if (keep.includes(item)) continue;
      item.removeAttribute(original);
      item.inert = false;
    }
    active.suppressed = active.suppressed.filter(item => keep.includes(item));
  }

  function release() {
    if (!active) return;
    const {host, group, buttons, keys} = active;
    const focused = buttons[keys.indexOf(host.shadowRoot.activeElement)];
    const returnFocus = focused && host.isConnected && (active.split ? slot : host.parentElement)?.contains(group) &&
      group.contains(focused);
    active.disconnect();
    // Until focus transfer finishes, the host still owns the group's inert
    // state. Never undo a restriction it applied from a focus callback.
    restoreExcept([]);
    host.remove();
    active = undefined;
    if (returnFocus && !unavailable(focused, group) && focused.checkVisibility({visibilityProperty:true}))
      focused.focus({preventScroll:true});
  }

  function clearCopies(container) {
    // A cloned template has neither shadow buttons nor command handlers.
    // Never inherit the mounted template's suppression.
    for (const copy of container.querySelectorAll(marker)) {
      if (copy === active?.host || active?.suppressed.includes(copy)) continue;
      if (copy.localName === lights) copy.remove();
      else {
        copy.removeAttribute(original);
        copy.inert = false;
      }
    }
  }

  function apply(title, row, mapped, path, pass, split) {
    if (!split) clearCopies(row);
    let order, edge, compact, next, columns;
    // Inspect the app's own tracks even when our previous layout is active.
    const inspectOriginal = active?.grid || active?.drag || active?.dialog || active?.sliding;
    if (inspectOriginal) hide.disabled = true;
    try {
      if (split) {
        next = split.next;
        order = next?.order;
        if (next?.gutter && bodyRule.marginInline !== next.gutter)
          bodyRule.setProperty('margin-inline', next.gutter, 'important');
      } else if (mapped === 'dialog') {
        next = dialogControls(slot, row, active?.host, resolveDialogTitle, path);
        order = next?.order;
      } else {
        const layout = arrangement(slot, title, row, active?.host, mapped, path);
        order = layout?.order;
        columns = layout?.columns;
        edge = layout?.edge;
        compact = layout?.compact;
        next = order && (mapped === 'sliding' ? slidingControls(title, row, active?.host, resolveFloatingTitle ?? resolveSlidingTitle) :
                         mapped === 'tabs' ? tabControls(row, active?.host, resolveTabTitle) :
                         mapped ? dragControls(row, active?.host, resolveButtons, mapped === 'drag-row',
                                              mapped === 'drag-grid') : controls(row));
        if (next && mapped === 'drag-grid') {
          const tracks = ['max-content', layout.dragTrack];
          if (next.flat) tracks.push('max-content');
          columns = (order === '1' ? tracks.reverse() : tracks).join(' ');
        }
      }
    } finally {
      if (inspectOriginal) hide.disabled = false;
    }
    if (disposed || pass !== revision) return;
    if (active && (!next || active.group !== next.group || active.host.parentElement !== row ||
        active.grid !== next.grid || active.drag !== next.drag || active.dialog !== next.dialog ||
        active.declared !== next.declared || active.rail !== next.rail || active.reserved !== next.reserved ||
        active.tabbed !== next.tabbed || active.wholeRow !== next.wholeRow)) release();
    if (disposed || pass !== revision || !next) return;
    const targets = next.targets ?? (next.flat ? next.buttons : [next.group]);
    if (active) {
      restoreExcept(targets);
      if (active.flat !== next.flat) {
        active.cancelPress();
        active.flat = next.flat;
      }
    }
    if (targets.some(item => !active?.suppressed.includes(item) &&
        (item.inert || item.hasAttribute(original)))) return release();
    // Read the application's own visibility without overwriting its CSS, hidden
    // state or bindings. The sheet is reinstated before returning to the renderer.
    if (active) hide.disabled = true;
    let shown;
    try {
      const visible = b => !b.hidden && b.checkVisibility({visibilityProperty:true});
      shown = !next.group.hidden;
      if (shown && (next.grid || mapped === true || mapped === 'drag-row' || mapped === 'drag-flex')) {
        // A Tauri skin can hide a single command without removing its node.
        // Keep every original in targets, even while its lamp is absent.
        const buttons = [], roles = [];
        next.buttons.forEach((button, i) => {
          // Opacity can hide either one command or its entire group.
          // Use the same fade-in handling as the title itself, so an
          // ancestor starting transparent does not delay the first frame.
          if (!button.hidden && titleVisible(button)) {
            buttons.push(button);
            roles.push(next.roles[i]);
          }
        });
        next.buttons = buttons;
        next.roles = roles;
      } else shown = shown && next.buttons.every(visible);
    } finally {
      if (active) hide.disabled = false;
    }
    if (!shown) return release();
    if (next.grid && (committed || order === '-1')) reverseTracks(columns);
    if (!active) {
      active = createLights(next, order, invoke);
      reconcileKeys(active, next);
      active.host.setAttribute(original, id);
      // Reserve space without publishing any new input or visible glyphs.
      if (next.reserved) active.host.style.visibility = 'hidden';
      if (next.dialog) active.host.dataset.dialogOrder = order;
      // Preserve the tab header's first/last child selectors. Flex order
      // places the lights on the physical left in either text direction.
      if (next.tabbed) row.insertBefore(active.host, next.group);
      else row.prepend(active.host);
    } else reconcileKeys(active, next);
    if (disposed || pass !== revision) return;
    if (getZoomFactor) scaleLights(active, getZoomFactor(view));
    const {host, keys, group, buttons} = active;
    const originalFocus = group.getRootNode().activeElement;
    function suppressOriginals() {
      active.suppressed = targets;
      for (const item of targets) {
        if (item.getAttribute(original) !== id) item.setAttribute(original, id);
        if (!item.inert) item.inert = true;
      }
    }
    if (next.reserved) {
      suppressOriginals();
      if (disposed || pass !== revision) return;
      if (targets.some(item => !item.inert || getComputedStyle(item).display !== 'none') ||
          !reservationFits(row, host)) return release();
      host.style.removeProperty('visibility');
    }
    if (active.edge !== edge || host.style.order !== order || !!active.compact !== !!compact) active.cancelPress();
    if (!next.wholeRow && !!active.compact !== !!compact) host.style.marginRight = compact ? 'auto' : '';
    active.compact = compact;
    active.edge = edge;
    if (host.style.order !== order) host.style.order = order;
    // Keep the click guard while all roles are hidden. Give the entire
    // original track and its padding back to the drag region.
    const empty = !keys.length;
    if (host.hidden !== empty) host.hidden = empty;
    if (next.grid && empty) host.removeAttribute('data-grid-order');
    else if (next.grid && host.dataset.gridOrder !== order) host.dataset.gridOrder = order;
    if (next.dialog && host.dataset.dialogOrder !== order) host.dataset.dialogOrder = order;
    for (let i = 0; i < keys.length; ++i) {
      const key = keys[i], button = buttons[i];
      const disabled = next.covered === true || unavailable(button, next.targets?.[i] ?? (next.flat ? button : group));
      const label = button.getAttribute('aria-label') || button.title || actions[active.roles[i]][1];
      if (key.disabled !== disabled) {
        active.cancelPress();
        key.disabled = disabled;
        if (disposed || pass !== revision) return;
      }
      if (key.title !== label) {
        key.title = label;
        key.setAttribute('aria-label', label);
      }
    }
    const css = getComputedStyle(host);
    if (empty ? css.display !== 'none' :
        css.order !== order || css.display !== 'flex' || css.position !== 'static' ||
        css.marginLeft !== '0px' || css.transform !== 'none' || css.translate !== 'none' ||
        css.scale !== 'none' || css.rotate !== 'none' ||
        css.pointerEvents === 'none' || host.closest('[inert]') || !host.clientWidth || !host.clientHeight ||
        keys.some(k => !titleVisible(k))) return release();
    // Check available space before suppressing the independent close link.
    // Only the grid tracks select the placement, including under mirroring.
    if (next.rail && (lightWidth(host) > row.clientWidth || host.clientHeight > row.clientHeight ||
        host.computedStyleMap().get('margin-right')?.toString() !== 'auto')) return release();
    if (next.dialog && (lightWidth(host) > next.gutter || css.justifySelf !== 'left' ||
        css.gridColumnStart !== (order === '1' ? '3' : '1') ||
        getComputedStyle(slot).display !== 'grid' || getComputedStyle(row).display !== 'grid' ||
        slot.scrollWidth > slot.clientWidth || row.clientWidth !== document.documentElement.clientWidth))
      return release();
    // Look up the focused source by identity. The original command order
    // is often different from the physical order of the lights.
    const focused = keys[buttons.findIndex((button, i) => button === originalFocus ||
      (next.direct && targets[i] === originalFocus))];
    if (focused && !focused.disabled) {
      // The observer is disconnected during layout. A blur handler can keep
      // every node but change command roles or add an unrelated tool. Resolve
      // the current row once before making the original controls inert.
      if (repairingFocus) return release();
      repairingFocus = true;
      try {
        focused.focus({preventScroll:true});
        if (!disposed && pass === revision) refresh();
      } finally { repairingFocus = false; }
      return;
    }
    // Keep individual disabled bindings app-owned, including on flat rows.
    if (!next.reserved) suppressOriginals();
    if ((!empty && mapped && getComputedStyle(row).paddingLeft !== '0px') ||
        ((next.tabbed || next.wholeRow || next.dialog || next.split || next.sliding) && css.webkitAppRegion !== 'no-drag') ||
        ((compact || next.wholeRow || next.declared) && host.computedStyleMap().get('margin-right')?.toString() !== 'auto') ||
        (next.wholeRow && lightWidth(host) >= row.clientWidth) ||
        (next.drag && (!next.drag.clientWidth || !next.drag.clientHeight)) ||
        (next.grid && !empty && (row.computedStyleMap().get('grid-template-columns').toString() !== columns ||
         !['stretch','normal'].includes(getComputedStyle(row).justifyContent))) ||
        targets.some(item => getComputedStyle(item).display !== 'none') || row.scrollWidth > row.clientWidth ||
        (next.split ? row.clientWidth !== row.parentElement.clientWidth :
          !fullWidth(row))) release();
  }

  function refresh() {
    if (disposed) return;
    const pass = ++revision;
    // A synchronous host refresh can precede mutation delivery.
    if (changes && active?.pressed) checkPress(changes.takeRecords());
    changes?.disconnect();
    const path = [];
    for (let item = slot; item; item = parentOf(item)) path.push(item);
    const first = slot.firstElementChild;
    const automatic = electron && !auxiliary && (!kind || kind === 'dom') &&
      !resolveButtons && !resolveTabTitle && !resolveDialogTitle && !resolveSplitTitle &&
      !resolveSlidingTitle && !resolveFloatingTitle && first && !first.matches('.titlebar,[data-window-titlebar]');
    const mapped = (electron && kind === 'reserved') || (automatic && first.matches('header,[role=banner]')) ? 'semantic' :
      electron && (kind === 'rail' || automatic) ? 'rail' :
      typeof (resolveFloatingTitle ?? resolveSlidingTitle) === 'function' ? 'sliding' :
      typeof resolveSplitTitle === 'function' ? 'split' :
      typeof resolveDialogTitle === 'function' ? 'dialog' :
      typeof resolveTabTitle === 'function' ? 'tabs' :
      typeof resolveButtons === 'function' && (first?.matches(dragRegion) ?
        'drag-row' : !!first?.querySelector(':scope > [data-tauri-drag-region],:scope > [data-window-drag]') &&
        (!committed || (getComputedStyle(first).display === 'grid' ? 'drag-grid' : 'drag-flex')));
    const title = mapped || first?.matches('.titlebar,[data-window-titlebar]') ? first : null;
    let split;
    let row = mapped === 'sliding' && !resolveFloatingTitle ? title?.firstElementChild : mapped || title?.matches('[data-window-titlebar],' + gridTitle) ? title :
      title?.querySelector(':scope > .titlebar-container');
    try {
      const root = slot.getRootNode();
      if (!slot.isConnected || slot.ownerDocument !== document ||
          (root !== document && !(root instanceof ShadowRoot))) {
        release();
        adopt(null);
        return;
      }
      adopt(root);
      if (suspended) {
        slot.setAttribute(frameMarker, '');
        release();
        return;
      }
      if (committed && slot.hasAttribute(frameMarker)) {
        cancelResume();
        slot.removeAttribute(frameMarker);
        if (row && (!document.documentElement.clientWidth || view.innerHeight < row.clientHeight)) {
          slot.setAttribute(frameMarker, '');
          awaitingViewport = true;
          view.addEventListener('resize', resumeClient, {once:true});
          return;
        }
      }
      // WebView2 may collapse its viewport between minimize and restore.
      // Keep the same grid and its hidden originals through that interval.
      // Revalidate on resize/visibility before allowing another command.
      if (row && row === title && active?.host.parentElement === row && collapsedTitle()) {
        active.cancelPress();
        return;
      }
      if ((mapped === 'split' || mapped === 'rail' || mapped === 'semantic') && title) {
        if (mapped === 'rail') {
          // A pane may contain a large document. Only its first strip can
          // carry cloned lamps or suppression markers from this renderer.
          for (const pane of title.children) {
            const strip = pane.firstElementChild;
            if (strip && getComputedStyle(strip).webkitAppRegion === 'drag') clearCopies(strip);
          }
        } else clearCopies(title);
        const refs = mapped === 'split' ? resolveSplitTitle(title) : null;
        if (disposed || pass !== revision) return;
        if (active) hide.disabled = true;
        try {
          split = mapped === 'rail' ? railTitle(title, active?.host) :
            mapped === 'semantic' ? semanticHeader(title, active?.host) :
            splitTitle(slot, title, active?.host, refs);
        }
        finally { if (active) hide.disabled = false; }
        row = split.row;
      }
      const eligible = !auxiliary || (slot.parentElement === document.body &&
        slot.matches('.monaco-workbench[role=application]') && title?.matches('.part.titlebar') &&
        row !== title && getComputedStyle(slot).display === 'flex' &&
        getComputedStyle(slot).flexDirection === 'column');
      if (eligible && row && (!committed || mapped) && (split || row === title || title.children.length === 1))
        apply(title, row, mapped, path, pass, split);
      else release();
    } catch (error) {
      if (!disposed && pass === revision) release();
      throw error;
    } finally {
      // A nested refresh already installed its own observers. Disposal must
      // never reconnect the retired window's resize or mutation listeners.
      if (!synchronous && !disposed && pass === revision) observeLayout(path, title, row, mapped, first, split);
    }
  }

  // Only title boxes, never animation ticks or descendant hover effects.
  // Completion and cancellation can restore eligibility with no DOM change.
  const effects = ['transitionstart','transitionend','transitioncancel',
    'animationstart','animationend','animationcancel'];
  function effectChanged(event) {
    if (event.target !== event.currentTarget || event.pseudoElement ||
        (event.propertyName && !/^(opacity|visibility|transform|translate|rotate|scale|clip-path|left|right|top|bottom|margin-.*|padding-.*)$/.test(event.propertyName)))
      return;
    active?.cancelPress();
    refresh();
  }
  function forgetBox(item) {
    for (const name of effects) item.removeEventListener(name, effectChanged);
    sizes.unobserve(item);
    observedBoxes.delete(item);
  }

  function observeLayout(path, title, row, mapped, first, split) {
    // A reparent or slot reassignment can leave the title, document
    // and all sizes unchanged. Update only the affected ancestry.
    const boxes = new Set([...path, title, row, ...(split?.boxes ?? [])].filter(Boolean));
    for (const old of observedBoxes) {
      if (boxes.has(old)) continue;
      forgetBox(old);
    }
    for (const item of boxes) {
      if (observedBoxes.has(item)) continue;
      sizes.observe(item);
      for (const name of effects) item.addEventListener(name, effectChanged);
      observedBoxes.add(item);
    }
    for (const projection of projections) {
      if (boxes.has(projection)) continue;
      projection.removeEventListener('slotchange', refresh);
      projections.delete(projection);
    }
    boundaries.clear();
    for (const item of path) {
      if (item instanceof HTMLSlotElement && !projections.has(item)) {
        item.addEventListener('slotchange', refresh);
        projections.add(item);
      }
      if (item.parentNode) boundaries.set(item.parentNode, item);
    }
    for (const parent of path)
      changes.observe(parent, {attributes:true, childList:parent === slot || boundaries.has(parent)});
    const roots = new Set(document.head ? [document.head] : []);
    for (const parent of boundaries.keys())
      if (parent instanceof ShadowRoot) {
        changes.observe(parent, {childList:true});
        roots.add(parent);
      }
    watchSheets(roots);
    if (split) {
      for (const item of split.boxes) changes.observe(item, layoutOptions);
      if (split.group && slot.contains(split.group)) changes.observe(split.group, commandOptions);
      return;
    }
    if (mapped === 'dialog')
      for (const item of [...slot.children].slice(1)) changes.observe(item, options);
    if (first && first !== row) changes.observe(first, layoutOptions);
    if (row) {
      changes.observe(row, layoutOptions);
      if (mapped === 'sliding') {
        for (const item of row.children)
          if (item !== active?.host) changes.observe(item, commandOptions);
        return;
      }
      for (const item of row.children) {
        const command = item.matches(groupSelector + ',.controls,[data-window-action]') ||
          (mapped && item === row.lastElementChild);
        if (command || mapped === 'tabs') {
          changes.observe(item, command ? commandOptions : {attributes:true});
          continue;
        }
        changes.observe(item, layoutOptions);
        for (const child of item.children)
          changes.observe(child, child.matches(groupSelector) ? commandOptions : {...options, childList:true});
      }
    }
  }

  function dispose() {
    if (disposed) return;
    disposed = true;
    changes?.disconnect();
    watchSheets(new Set());
    for (const item of observedBoxes) forgetBox(item);
    sizes?.disconnect();
    for (const projection of projections) projection.removeEventListener('slotchange', refresh);
    projections.clear();
    boundaries.clear();
    slot.removeEventListener('click', guardOriginal, true);
    cancelResume();
    if (committed) slot.removeAttribute(frameMarker);
    view.removeEventListener('resize', viewportChanged);
    document.removeEventListener('visibilitychange', viewportChanged);
    theme.removeEventListener('change', refresh);
    document.removeEventListener('beforetoggle', dialogChanged, true);
    document.removeEventListener('fullscreenchange', refresh);
    navigator.windowControlsOverlay?.removeEventListener('geometrychange', refresh);
    release();
    adopt(null);
    owners.delete(slot);
  }

  owners.set(slot, dispose);
  slot.addEventListener('click', guardOriginal, true);
  if (synchronous) return {refresh, dispose, cancelPress:() => active?.cancelPress(),
    suspend(value) {
      cancelResume();
      suspended = value;
      refresh();
    },
    ready(restoring = false) {
      // Switching from the native frame while minimized releases the
      // previous lights. Only restoration can provide the missing viewport.
      // Keep the original controls suppressed until the resize commit.
      if (restoring && committed && awaitingViewport && !suspended && !disposed &&
          slot.isConnected && slot.hasAttribute(frameMarker)) return true;
      return !!active?.host.isConnected && (restoring || !collapsedTitle()) &&
        !active.host.hidden && active.roles.includes(0);
    }};
  view.addEventListener('resize', viewportChanged);
  document.addEventListener('visibilitychange', viewportChanged);
  theme.addEventListener('change', refresh);
  document.addEventListener('beforetoggle', dialogChanged, true);
  document.addEventListener('fullscreenchange', refresh);
  navigator.windowControlsOverlay?.addEventListener('geometrychange', refresh);
  try { refresh(); } catch (error) { dispose(); throw error; }
  return {refresh, dispose};
}

function observeTitlePath(slot, changed) {
  // Watch only the composed title path and its direct stylesheets. An
  // assigned subtree may move without any DOM mutation or size change.
  const path=new Set(), roots=new Map();
  const sheetNode=node=>node.localName==='style' || node.localName==='link';
  const sheetOptions={childList:true,subtree:true,characterData:true,
    attributes:true,attributeFilter:['media','disabled','href','rel','type']};
  function relevant(record) {
    const node=record.target;
    if (sheetNode(node) || node.parentNode?.localName==='style') return true;
    if (record.type==='childList' && (node instanceof ShadowRoot || node===document.head)) {
      for (const item of record.removedNodes) if (path.has(item) || sheetNode(item)) return true;
      for (const item of record.addedNodes) if (sheetNode(item)) return true;
      return false;
    }
    if (document.head?.contains(node)) return false;
    if (record.type!=='childList' || node===slot || !path.has(node)) return true;
    // A renderer moving the existing title removes it from its old parent.
    // Unrelated insertions (including long lists) require no inspection.
    for (const item of record.removedNodes) if (path.has(item)) return true;
    return false;
  }
  function projectionChanged({target}) {
    if (path.has(target)) return changed();
    for (const item of path) if (item.assignedSlot===target) return changed();
  }
  function motion(event) {
    if (event.pseudoElement || !path.has(event.target) ||
        (event.propertyName && !/^(opacity|visibility|transform|translate|rotate|scale|left|margin-left|padding-left|grid-template-columns)$/.test(event.propertyName))) return;
    changed();
  }
  function sheetLoaded(event) {
    if (event.target.matches?.('link[rel~=stylesheet]')) changed();
  }
  function watchPath() {
    path.clear();
    const next=new Set([document]);
    for (let item=slot; item; item=parentOf(item)) {
      path.add(item);
      if (item!==slot) changes.observe(item,{childList:true,attributes:true,
        attributeFilter:['class','style','inert','hidden','dir','slot','name']});
      if (item.parentNode instanceof ShadowRoot) next.add(item.parentNode);
      // Retain the projection source while an unassigned node is hidden.
      if (item.parentElement?.shadowRoot) next.add(item.parentElement.shadowRoot);
    }
    for (const [root,controller] of roots) if (!next.has(root)) {
      controller.abort();
      roots.delete(root);
    }
    for (const root of next) {
      if (!roots.has(root)) {
        const controller=new AbortController();
        const capture={capture:true,signal:controller.signal};
        roots.set(root,controller);
        if (root!==document) root.addEventListener('slotchange',projectionChanged,capture);
        for (const name of ['transitionstart','transitionend','transitioncancel',
                            'animationstart','animationend','animationcancel'])
          root.addEventListener(name,motion,capture);
        root.addEventListener('load',sheetLoaded,capture);
        root.addEventListener('error',sheetLoaded,capture);
      }
      if (root!==document) {
        changes.observe(root,{childList:true});
        for (const child of root.children) if (sheetNode(child)) changes.observe(child,sheetOptions);
      }
    }
    if (document.head) changes.observe(document.head,sheetOptions);
  }
  const changes = new MutationObserver(records => {
    if (records.some(relevant)) changed();
  });
  function disposePath() {
    changes.disconnect();
    for (const controller of roots.values()) controller.abort();
    roots.clear();
    path.clear();
  }
  return {changes, watchPath, relevant, disposePath};
}

function unshiftedTitle(slot, inset = false) {
  for (let node=slot; node; node=parentOf(node)) {
    const css=getComputedStyle(node);
    if (css.transform!=='none' || css.translate!=='none' || css.rotate!=='none' || css.scale!=='none' ||
        css.marginLeft!=='0px' || ((node!==slot || !inset) && css.paddingLeft!=='0px') || css.borderLeftWidth!=='0px' ||
        (css.position!=='static' && !['auto','0px'].includes(css.left))) return false;
  }
  return true;
}

// A grid line is a layout slot. The host retains its own explicit or
// auto-placed business cell. An RTL flip may leave a transient implicit row
// until the lights have moved to their new column in this same update.
function leadingGridTrack(row, bar, mounted) {
  const rtl=row.direction==='rtl';
  if (!/^[\d.]+px [\d.]+px$/.test(row.gridTemplateColumns) ||
      (!mounted && !/^[\d.]+px$/.test(row.gridTemplateRows)) ||
      !['auto',rtl?'1':'2'].includes(bar.gridColumnStart) ||
      !['auto','span 1'].includes(bar.gridColumnEnd) ||
      !['auto','1'].includes(bar.gridRowStart) || !['auto','span 1'].includes(bar.gridRowEnd)) return null;
  return rtl?'2':'1';
}

// A host may hand off a *dedicated* painted title. Never infer a title
// from arbitrary application canvases. The host owns the full-width row,
// its height, and the lifetime of the native drag/command handlers.
export function installCanvasTitleLayout(slot, {resolve, suspend, getZoomFactor, [electronCommit]:manual}) {
  if (window !== window.top || !(slot instanceof HTMLElement) || slot.ownerDocument !== document ||
      !slot.isConnected || owners.has(slot) || typeof resolve !== 'function' || typeof suspend !== 'function')
    throw new Error('Expected a dedicated top-level canvas title slot and a host handoff');
  let active, busy = false, disposed = false;
  const {changes,watchPath,relevant,disposePath}=manual ? {} : observeTitlePath(slot,()=>{
    active?.cancelPress();
    refresh();
  });
  const size = manual ? null : new ResizeObserver(() => { active?.cancelPress(); refresh(); });
  const events = new AbortController();
  const watch = {signal:events.signal};
  const roles = ['close','minimize','maximizeRestore'];
  function model(canvas) {
    if (!(canvas instanceof HTMLCanvasElement) || !canvas.matches('[data-window-titlebar]') ||
        canvas.childElementCount || canvas.textContent.trim() || canvas.hidden ||
        canvas.ownerDocument !== document || slot.closest('form,[contenteditable=true]')) return;
    const host = resolve(canvas);
    if (!host || host.exclusive !== true || typeof host.close !== 'function' ||
        roles.some(name => host[name] != null && typeof host[name] !== 'function')) return;
    return host;
  }
  // Watch the declared sibling even when it temporarily leaves too little
  // room for the lights. Its intrinsic width can change without a mutation
  // on either the slot or the toolbar (e.g. a font load or a nested label).
  let observedTools=[];
  // Snapshot the two original nodes. Renderers can recycle the same array
  // and replace just one toolbar before the previous gesture is delivered.
  function toolbars(tools) {
    if (!tools) return [];
    return Array.isArray(tools) ? tools.slice() : [tools];
  }
  function sameTools(a,b) {
    return a.length===b.length && a.every((item,i)=>item===b[i]);
  }
  function observeTools(next) {
    for (const item of observedTools) if (!next.includes(item)) size.unobserve(item);
    for (const item of next) if (!observedTools.includes(item)) size.observe(item);
    observedTools=next;
  }
  function track(item, bars) {
    if (item.parentElement!==slot || slot.childElementCount!==bars.length+1) return null;
    const row=getComputedStyle(slot);
    if (row.writingMode!=='horizontal-tb' || row.paddingLeft!=='0px' || row.borderLeftWidth!=='0px') return null;
    // Width alone cannot establish a leading edge. A skin can move the
    // whole title without resizing it. Leave placement to the parent.
    if (!unshiftedTitle(slot)) return null;
    if (!bars.length) {
      if (row.display!=='grid') return '0';
      // The canvas owns every explicit column. Avoid implicit rows or a
      // generated sibling that would compete with the drag surface.
      if (!/^[\d.]+px$/.test(row.gridTemplateRows)) return null;
      for (const pseudo of ['::before','::after']) {
        const cell=getComputedStyle(slot,pseudo);
        if (cell.display!=='none' && !['none','normal'].includes(cell.content) &&
            !['absolute','fixed'].includes(cell.position)) return null;
      }
      return 'span';
    }
    for (const tools of bars) {
      if (!(tools instanceof HTMLElement) || tools===item || tools.parentElement!==slot ||
          tools.matches('canvas,form')) return null;
      const bar=getComputedStyle(tools);
      if (bar.order!=='0' || !['static','relative'].includes(bar.position) || bar.display==='contents') return null;
    }
    if (row.display==='grid' && bars.length===2) {
      // Two separate business groups own the remaining tracks. Reserve
      // only the leading one. Neither original toolbar is moved or wrapped.
      if (!/^[\d.]+px [\d.]+px [\d.]+px$/.test(row.gridTemplateColumns) ||
          (!active && !/^[\d.]+px$/.test(row.gridTemplateRows)) || row.gridAutoFlow!=='row') return null;
      const first=row.direction==='rtl'?'3':'1';
      const available=new Set(['1','2','3']);
      available.delete(first);
      for (const tools of bars) {
        const bar=getComputedStyle(tools);
        if (bar.display==='none' || !['auto','span 1'].includes(bar.gridColumnEnd) ||
            !['auto','1'].includes(bar.gridRowStart) || !['auto','span 1'].includes(bar.gridRowEnd) ||
            (bar.gridColumnStart!=='auto' && !available.delete(bar.gridColumnStart))) return null;
      }
      return 'grid'+first;
    }
    const reverse=(row.direction==='rtl') !== (row.flexDirection==='row-reverse');
    if (bars.length===2) {
      if (item.previousElementSibling!==bars[0] || item.nextElementSibling!==bars[1] ||
          row.display!=='flex' || row.flexWrap!=='nowrap' ||
          !['row','row-reverse'].includes(row.flexDirection)) return null;
      return reverse?'split1':'split-1';
    }
    const bar=getComputedStyle(bars[0]);
    if (row.display==='grid') {
      // Only a single row with two tracks. Reserve the physical left track
      // by grid line, letting the existing toolbar occupy its own track.
      const column=leadingGridTrack(row,bar,active);
      return column && 'grid'+column;
    }
    if (row.display!=='flex' || row.flexWrap!=='nowrap' ||
        !['row','row-reverse'].includes(row.flexDirection)) return null;
    return reverse ? '1' : '-1';
  }
  function release() {
    if (!active) return;
    const old = active;
    active = undefined;
    old.disconnect();
    old.cancelPress();
    // A host replacing its entire page owns the new content. Never put
    // the retired canvas back into that page.
    if (old.row.parentNode === slot && !old.canvas.parentNode) old.row.replaceWith(old.canvas);
    else old.row.remove();
    old.resume();
  }
  function ownsRow(a) {
    return a && slot.isConnected && a.row.parentNode===slot &&
      a.row.firstElementChild === a.host && a.row.lastElementChild === a.drag && a.row.childElementCount === 2 &&
      !a.canvas.parentNode && a.host.isConnected && !blockedAbove(slot) && !document.fullscreenElement;
  }
  function valid(a) {
    return ownsRow(a) && track(a.row,a.bars)===a.order;
  }
  function invoke(host, event) {
    const a = active;
    if (busy) return;
    if (!valid(a) || a.host !== host || !a.accept(event) || blockedByModal(host) ||
        !titleVisible(host) || changes?.takeRecords().some(relevant)) {
      refresh();
      return;
    }
    const index = a.keys.indexOf(event.target);
    if (index < 0 || a.keys[index].disabled || !a.keys[index].isConnected) return;
    const current = model(a.canvas);
    const role = roles[a.roles[index]];
    if (!current || !sameTools(toolbars(current.tools),a.bars) || current[role] !== a.buttons[index] || current.disabled?.[role] ||
        current.revision !== a.revision || !valid(a)) return;
    current[role]();
  }
  function refresh() {
    if (busy || disposed) return;
    busy = true;
    changes?.disconnect();
    try {
      if (active && !ownsRow(active)) release();
      if (!slot.isConnected || slot.childElementCount > 3 || blockedAbove(slot) ||
          document.fullscreenElement || [...slot.childNodes].some(n => n.nodeType === 3 && n.textContent.trim()))
        return release();
      const canvas = active?.canvas ?? [...slot.children].find(n=>n instanceof HTMLCanvasElement);
      const data = model(canvas);
      if (!data || disposed) return release();
      if (Array.isArray(data.tools) && data.tools.length!==2) return release();
      const bars=toolbars(data.tools);
      const order=track(active?.row ?? canvas, bars);
      if (order===null) return release();
      if (!manual) observeTools(bars);
      if (!active) {
        if (canvas.parentNode !== slot || !titleVisible(canvas)) return;
        const row = document.createElement('div'), drag = document.createElement('div');
        row.style.cssText = 'display:flex;flex-flow:row nowrap;direction:ltr;align-items:stretch;inline-size:100%;block-size:100%;box-sizing:border-box;padding:0;margin:0';
        drag.setAttribute('data-tauri-drag-region','');
        drag.style.cssText = 'flex:1 1 auto;min-width:0;overflow:hidden;white-space:nowrap;text-overflow:ellipsis;align-content:center;-webkit-app-region:drag';
        const group = createLights({group:slot,direct:true}, '-1', invoke);
        row.append(group.host, drag);
        let resume;
        try { resume = suspend(canvas); }
        catch (error) { group.disconnect(); throw error; }
        if (typeof resume !== 'function') { group.disconnect(); return; }
        active = Object.assign(group, {row, drag, canvas, resume});
        if (disposed || canvas.parentNode !== slot) return release();
        canvas.replaceWith(row);
      }
      const a = active;
      scaleLights(a, getZoomFactor ? getZoomFactor(window) : data.zoomFactor);
      // A toolbar may be rebuilt in the same render pass. Keep the title
      // nodes and the suspension lease, even if the new sibling comes first.
      const split=order.startsWith('split');
      if (!a.bars || !sameTools(a.bars,bars)) {
        a.cancelPress();
        a.bars=bars;
        a.row.style.flex=bars.length?'1 1 0':'';
        a.row.style.minWidth=bars.length?'0':'';
        a.row.style.inlineSize=bars.length?'auto':'100%';
      }
      if (order!==a.order) {
        a.cancelPress();
        a.order=order;
        // Flatten only our own replacement. The original Flex container
        // places the lights first and keeps the drag surface between the
        // existing tools. Neither toolbar is reparented, even in RTL.
        a.row.style.display=split?'contents':'flex';
        a.host.style.order=split?order.slice(5):'-1';
        a.drag.style.flex=split?'1 1 0':'1 1 auto';
        a.drag.style.alignSelf=split?'stretch':'';
        a.row.style.order=order.startsWith('grid') || order==='span' || split?'0':order;
        a.row.style.gridColumn=order==='span'?'1 / -1':order.startsWith('grid')?order.slice(-1):'';
        a.row.style.gridRow=order==='span' || order.startsWith('grid')?'1':'';
      }
      const selected = [0,1,2].filter(i => data[roles[i]]);
      reconcileKeys(a, {roles:selected, buttons:selected.map(i => data[roles[i]])});
      if (a.revision !== data.revision) a.cancelPress();
      a.revision = data.revision;
      if (a.drag.textContent !== (data.title ?? '')) a.drag.textContent = data.title ?? '';
      for (const [i,key] of a.keys.entries()) {
        const role = a.roles[i], disabled = !!data.disabled?.[roles[role]];
        if (key.disabled !== disabled) a.cancelPress();
        key.disabled = disabled;
        key.setAttribute('aria-label', actions[role][1]);
      }
      // Reject a clipped row or a skin overriding the leading slot.
      // Sizes are only a fit check. The parent layout places both items.
      const placed=getComputedStyle(a.row);
      const leading=order==='span' ?
        placed.gridColumnStart==='1' && placed.gridColumnEnd==='-1' && placed.gridRowStart==='1' &&
        a.row.offsetWidth===slot.clientWidth :
        split ?
        placed.display==='contents' && getComputedStyle(a.host).order===order.slice(5) &&
        getComputedStyle(a.drag).order==='0' && slot.scrollWidth<=slot.clientWidth &&
        bars.every(bar=>bar.scrollWidth<=bar.clientWidth) :
        order.startsWith('grid') ?
        /^[\d.]+px$/.test(getComputedStyle(slot).gridTemplateRows) &&
        placed.gridColumnStart===order.slice(-1) && placed.gridColumnEnd==='auto' &&
        placed.gridRowStart==='1' && placed.gridRowEnd==='auto' &&
        ['normal','stretch'].includes(placed.justifySelf==='auto'?getComputedStyle(slot).justifyItems:placed.justifySelf) &&
        slot.scrollWidth<=slot.clientWidth && bars.every(bar=>bar.scrollWidth<=bar.clientWidth) :
        placed.order===order;
      if (!valid(a) || (!split && lightWidth(a.host) > a.row.clientWidth) || !leading ||
          !lightsFit(a.host) || slot.clientHeight < a.host.clientHeight * (Number(a.host.style.zoom) || 1) ||
          !fullWidth(slot) ||
          placed.direction !== 'ltr' || (!split && placed.display !== 'flex') ||
          !titleVisible(a.host)) release();
    } catch (error) {
      release();
      throw error;
    } finally {
      busy = false;
      if (!manual && !disposed) {
        if (observedTools.length) observeTools(observedTools.filter(bar=>slot.isConnected && bar.parentElement===slot));
        changes.observe(slot, {childList:true,attributes:true});
        if (!active && slot.childElementCount<=3) for (const child of slot.children)
          changes.observe(child, {attributes:true, childList:true});
        if (active) {
          changes.observe(active.row, {childList:true,attributes:true});
          changes.observe(active.canvas, {attributes:true,childList:true});
          for (const bar of active.bars) changes.observe(bar, {attributes:true});
        }
        watchPath();
      }
    }
  }
  function dispose() {
    if (disposed) return;
    disposed = true;
    disposePath?.();
    size?.disconnect();
    events.abort();
    owners.delete(slot);
    release();
  }
  owners.set(slot, dispose);
  if (manual) {
    try { refresh(); } catch (error) { dispose(); throw error; }
    return {refresh, dispose, cancelPress:() => active?.cancelPress(),
      ready:() => !!active?.host.isConnected && active.roles.includes(0)};
  }
  size.observe(slot);
  document.addEventListener('fullscreenchange', refresh, watch);
  window.addEventListener('resize', refresh, watch);
  try { refresh(); } catch (error) { dispose(); throw error; }
  return {refresh, dispose};
}

// Main process, before constructing an opted-in Windows BrowserWindow.
// The renderer supplies its own commands and releases the old overlay gutter.
// Never toggle an already-visible native frame.
export function withoutElectronOverlay(options) {
  if (options?.frame !== false || options.titleBarStyle !== 'hidden' ||
      !(options.titleBarOverlay === true || (options.titleBarOverlay &&
        typeof options.titleBarOverlay === 'object' && !Array.isArray(options.titleBarOverlay))))
    throw TypeError('Expected a frameless window with a hidden title and native overlay');
  const result = {...options};
  delete result.titleBarOverlay;
  return result;
}

// A draggable header may render the ellipsized label and its actions
// directly, without a toolbar wrapper. CSS retains both host insets and
// shrinks only the text. Never take a second set of window controls.
// In a host-committed caption a non-interactive, empty flex item
// can reserve the drag space between the menu and the right-side tools.
const titleSpacer = 'div[aria-hidden="true"]:empty,span[aria-hidden="true"]:empty';
const titleLabel = 'span,h1,h2,h3,h4,h5,h6,div[role="heading"],p[role="heading"]';
function inlineLabelHeader(header, parts, state, actionsOnly = false) {
  const row = getComputedStyle(header);
  if (row.display !== 'flex' || row.webkitAppRegion !== 'drag' || row.writingMode !== 'horizontal-tb' ||
      row.flexWrap !== 'nowrap' || !['row','row-reverse'].includes(row.flexDirection) ||
      !['normal','start','stretch','flex-start','space-between'].includes(row.justifyContent) ||
      !unshiftedTitle(header,true) || !fullWidth(header) || !titleVisible(header) ||
      header.querySelector(groupSelector+', [data-window-action]') ||
      ['::before','::after'].some(p => !['none','normal'].includes(getComputedStyle(header,p).content))) return;
  let rail, spacer = false;
  for (const part of parts) {
    const css = getComputedStyle(part);
    if (css.order !== '0' || !['static','relative'].includes(css.position) ||
        css.transform !== 'none' || css.translate !== 'none' || css.scale !== 'none' || css.rotate !== 'none' ||
        css.marginLeft.startsWith('-') || css.marginRight.startsWith('-') ||
        css.position === 'relative' && (css.left !== 'auto' || css.right !== 'auto') ||
        part.isContentEditable || part.localName === lights) return;
    if (css.flexGrow !== '0') {
      if (rail || css.flexShrink === '0' || css.minWidth !== '0px') return;
      spacer = part.matches(titleSpacer);
      if (spacer) {
        if (part.hasAttribute('tabindex') || part.hasAttribute('role') || part.shadowRoot ||
            css.webkitAppRegion !== 'drag' ||
            ['::before','::after'].some(p => !['none','normal'].includes(getComputedStyle(part,p).content))) return;
      } else if (!part.matches(titleLabel) || part.childElementCount || css.textOverflow !== 'ellipsis' ||
                 css.whiteSpace !== 'nowrap' || !['hidden','clip'].includes(css.overflowX) ||
                 !titleVisible(part)) return;
      rail = part;
    } else if (part.matches('button,input,a[href]')) {
      if (css.webkitAppRegion !== 'no-drag') return;
    } else if (!['flex','grid'].includes(css.display) ||
               [...part.querySelectorAll('button,input,a[href]')].some(
                 control => getComputedStyle(control).webkitAppRegion !== 'no-drag')) return;
  }
  // A spacer must be the only element giving up space. In particular
  // do not squeeze menu items or move a floating navigation surface.
  if (spacer && (!parts.some(node => node.matches('button,a[href],input') ||
      node.querySelector('button,a[href],input')) ||
      parts.some(node => node !== rail && getComputedStyle(node).flexShrink !== '0'))) return;
  // Some explicitly declared window headers omit the title entirely.
  // Use the row as the stable anchor while its command groups change.
  if (actionsOnly) {
    if (rail || !parts.length || !parts.some(part => part.matches('button,input,a[href]') ||
        part.querySelector('button,input,a[href]'))) return;
    rail = header;
  }
  if (!rail) return;
  const reverse = (row.direction === 'rtl') !== (row.flexDirection === 'row-reverse');
  return {state,rail,rails:parts,order:reverse ? '1' : '-1',column:'',centered:false,mirrored:false,
    labelRow:true, actionsOnly};
}

// A pass-through shell leaves interaction to children of two measured
// edge grids and a flexible center. Only the light strip opts into hit testing.
function shellHeader(header, style, children, state) {
  // Only empty, non-interactive separators may be out of flow. Never
  // move a panel or an independently positioned command over the lights.
  if (style.display !== 'flex' || style.webkitAppRegion !== 'drag' ||
      style.writingMode !== 'horizontal-tb' || style.flexWrap !== 'nowrap' ||
      !['row','row-reverse'].includes(style.flexDirection) ||
      !unshiftedTitle(header) || !fullWidth(header) || !titleVisible(header) ||
      header.querySelector(groupSelector+', [data-window-action]')) return;
  for (const pseudo of ['::before','::after']) {
    const p=getComputedStyle(header,pseudo);
    if (!['none','normal'].includes(p.content) &&
        !(p.content==='""' && p.pointerEvents==='none' && p.position==='absolute')) return;
  }
  const rails=[];
  for (const node of children) {
    const c=getComputedStyle(node);
    if (c.pointerEvents!=='none' || c.order!=='0' || c.transform!=='none' || c.translate!=='none' ||
        c.marginLeft.startsWith('-') || c.marginRight.startsWith('-')) return;
    if (node.matches('div[aria-hidden="true"]:empty') && !node.hasAttribute('tabindex') &&
        (c.position==='absolute' || c.flexShrink==='0' && c.flexGrow==='0' && c.position==='static')) continue;
    if (!['static','relative'].includes(c.position) || !['auto','0px'].includes(c.left) || !['auto','0px'].includes(c.right)) return;
    rails.push(node);
  }
  if (rails.length!==3) return;
  const mid=getComputedStyle(rails[1]);
  if (mid.display!=='flex' || mid.flexGrow==='0' || mid.flexShrink==='0' || mid.minWidth!=='0px') return;
  for (const edge of [rails[0],rails[2]]) {
    const grid=edge.computedStyleMap?.().get('grid-template-columns')?.toString();
    if (getComputedStyle(edge).display!=='grid' || !/^max-content minmax\(0(?:px)?,\s*auto\)$/.test(grid) ||
        edge.children.length!==2 || !edge.firstElementChild.matches('div[aria-hidden="true"]:empty')) return;
    const measure=getComputedStyle(edge.firstElementChild), controls=getComputedStyle(edge.lastElementChild);
    if (measure.gridColumnStart!=='1' || measure.gridRowStart!=='1' || measure.pointerEvents!=='none' ||
        controls.gridColumnStart!=='1' || controls.gridColumnEnd!=='-1' || controls.gridRowStart!=='1' ||
        !['static','relative'].includes(controls.position)) return;
  }
  const reverse=(style.direction==='rtl')!==(style.flexDirection==='row-reverse');
  return {state,rail:rails[1],rails,shell:true,order:reverse?'1':'-1',column:'',centered:false,mirrored:false};
}

// A host-committed header can place tool groups and one elastic rail
// directly beside one another. Keep the original nodes, event delegation,
// focus order, gaps and writing direction. Only add an intrinsic grid track.
function parallelHeader(header, style, rails, state) {
  if (rails.length < 2 || rails.length > 3 || style.writingMode !== 'horizontal-tb' ||
      style.webkitAppRegion !== 'drag' || !unshiftedTitle(header) || !fullWidth(header) ||
      !['normal','stretch','start','flex-start','space-between'].includes(style.justifyContent) ||
      ['::before','::after'].some(p => !['none','normal'].includes(getComputedStyle(header,p).content))) return;
  const cells = rails.map(node => getComputedStyle(node));
  if (cells.some(c => !['grid','flex'].includes(c.display) || c.order !== '0' ||
      !['static','relative'].includes(c.position) || c.transform !== 'none' || c.translate !== 'none' ||
      c.marginLeft.startsWith('-') || c.marginRight.startsWith('-'))) return;
  const rtl = style.direction === 'rtl';
  let column = '', tracks = '', areas = '', placement = '', order = '0', elastic;
  if (style.display === 'flex') {
    if (style.flexWrap !== 'nowrap' || !['row','row-reverse'].includes(style.flexDirection)) return;
    const growing = cells.filter(c => c.flexGrow !== '0');
    if (growing.length !== 1 || growing[0].flexShrink === '0') return;
    elastic = cells.indexOf(growing[0]);
    order = rtl !== (style.flexDirection === 'row-reverse') ? '1' : '-1';
  } else if (style.display === 'grid') {
    const template = header.computedStyleMap?.().get('grid-template-columns')?.toString();
    if (!template || style.gridAutoFlow !== 'row') return;
    const named = style.gridTemplateAreas !== 'none';
    if (!named && cells.some((c,i) => !['auto',String(i+1)].includes(c.gridColumnStart) ||
          !['auto','span 1'].includes(c.gridColumnEnd) || !['auto','1'].includes(c.gridRowStart) ||
          !['auto','span 1'].includes(c.gridRowEnd))) return;
    const parts = template.replace(/minmax\(0(?:px)?,\s*1fr\)/g,'1fr').split(' ');
    if (parts.length !== cells.length || parts.some(x => !['auto','max-content','1fr'].includes(x)) ||
        parts.filter(x => x === '1fr').length !== 1) return;
    elastic = parts.indexOf('1fr');
    if (named) {
      // Each original area must describe exactly one complete cell. Keep
      // named placement intact even when visual order differs from DOM order.
      const row = /^"([^"]+)"$/.exec(style.gridTemplateAreas);
      if (!row) return;
      const names = row[1].split(' '), assigned = cells.map(c => c.gridColumnStart);
      if (names.length !== cells.length || new Set(names).size !== cells.length ||
          names.some(name => !/^-?[_\p{L}][\p{L}\p{M}\p{N}_-]*$/u.test(name)) ||
          new Set(assigned).size !== cells.length || cells.some((c,i) =>
            !names.includes(assigned[i]) || c.gridColumnEnd !== assigned[i] ||
            c.gridRowStart !== assigned[i] || c.gridRowEnd !== assigned[i])) return;
      elastic = assigned.indexOf(names[elastic]);
      placement = assigned.join(' ');
      areas = rtl ? '"'+row[1]+' ."' : '". '+row[1]+'"';
    }
    tracks = rtl ? template+' auto' : 'auto '+template;
    column = rtl ? '-2' : '1';
  } else return;
  if (cells[elastic].minWidth !== '0px') return;
  return {state,rail:rails[elastic],rails,order,column,tracks,areas,placement,centered:false,mirrored:false};
}

// A symmetric grid keeps its middle command area aligned with the window.
// Inserting a sibling of the whole grid would shift that centre by half a strip.
function balancedCell(rail, inner, state, host) {
  const cells = [...rail.children];
  if (cells.length !== 3 || inner.gridAutoFlow !== 'row' || inner.gridTemplateAreas !== 'none' ||
      [...rail.childNodes].some(n => n.nodeType === 3 && n.textContent.trim()) ||
      ['::before','::after'].some(p => !['none','normal'].includes(getComputedStyle(rail,p).content))) return;
  for (const [i,cell] of cells.entries()) {
    const c = getComputedStyle(cell);
    if (!(cell instanceof HTMLElement) || c.display !== 'flex' || c.order !== '0' ||
        !['static','relative'].includes(c.position) || c.transform !== 'none' || c.translate !== 'none' ||
        !['auto',String(i+1)].includes(c.gridColumnStart) || !['auto','span 1'].includes(c.gridColumnEnd) ||
        !['auto','1'].includes(c.gridRowStart) || !['auto','span 1'].includes(c.gridRowEnd)) return;
  }
  const pocket = cells[inner.direction === 'rtl' ? 2 : 0];
  const c = getComputedStyle(pocket);
  if (c.flexWrap !== 'nowrap' || !['row','row-reverse'].includes(c.flexDirection) ||
      c.pointerEvents === 'none' || pocket.closest('button,a,input,[inert],[contenteditable=true]') ||
      [...pocket.children].some(n => n !== host && getComputedStyle(n).order !== '0')) return;
  const reversed = (c.direction === 'rtl') !== (c.flexDirection === 'row-reverse');
  return {state, rail, pocket, order:reversed ? '1' : '-1', column:'', centered:false, mirrored:false};
}

// A paired overlay width can coexist with an independent, empty control
// spacer in the trailing toolbar. Require the exact same CSS reservation
// and an empty decoration slot. Never claim a populated application tool.
function reservedCell(rail, width) {
  if (!width.startsWith('paired:')) return;
  // env() preserves the original tokens while CSSOM serializes the
  // spacer's length. Compare the two after the same CSS normalization.
  const fallback = / - (\d+(?:\.\d+)?)px\)\)$/.exec(width);
  if (!fallback) return;
  const end = rail.lastElementChild;
  const slot = end?.lastElementChild;
  const space = slot?.previousElementSibling;
  if (!end?.matches('[data-tauri-drag-region]') ||
      !slot?.matches('div[data-tauri-decorum-tb]:empty') ||
      !space?.matches('div:empty') || space.attributes.length > 2 ||
      [...space.attributes].some(a => !['class','style'].includes(a.name)) ||
      space.style.length !== 1 || !space.style.width ||
      space.style.width !== CSS.px(Number(fallback[1])).toString() ||
      getComputedStyle(space).flexShrink !== '0' ||
      ['::before','::after'].some(p => !['none','normal'].includes(getComputedStyle(space,p).content))) return;
  return space;
}

function sameHeaderRails(current, active) {
  if (current.shell !== active.shell || current.labelRow !== active.labelRow || current.pocket !== active.pocket ||
      active.host.parentNode !== active.group) return false;
  return current.rail === active.rail && current.rails?.length === active.rails?.length &&
    !current.rails?.some((node,i) => node !== active.rails[i]);
}

// The header itself is stable. Its responsive grid or tab rail can be rebuilt
// by the renderer without replacing the owner's command endpoints.
export function installElectronHeader(header, resolve, mode) {
  const manual = mode === electronCommit;
  // An explicitly bound Electron header may declare dragging solely via
  // app-region. Keep the original marker contract for marked rows and
  // discovery-based callers, including withdrawal of the marker.
  const markerRequired = !manual || header?.hasAttribute?.('data-tauri-drag-region');
  if (window !== window.top || !(header instanceof HTMLElement) ||
      !header.matches('header') || header.ownerDocument !== document ||
      (markerRequired && !header.hasAttribute('data-tauri-drag-region')) ||
      header.closest('form,[contenteditable=true]') || owners.has(header) || typeof resolve !== 'function')
    throw TypeError('Expected an unclaimed top-level drag header');
  const names = ['close','minimize','maximizeRestore'];
  const events = new AbortController(), watch = {signal:events.signal};
  function changed() {
    active?.cancelPress();
    refresh();
  }
  const {changes:observer,watchPath,relevant,disposePath}=manual ? {} : observeTitlePath(header,changed);
  const size = manual ? null : new ResizeObserver(changed);
  const overlay = navigator.windowControlsOverlay;
  let active, disposed = false, busy = false;
  // Preserve a centered business rail without centering the lamps with it.
  // Scope the temporary grid tracks to our own child, never to other headers.
  const railId=String(++headerSequence);
  let balance, scope, appliedTracks;
  function setBalance(centered, mirrored = false, tracks = '', nested = false) {
    const enabled = centered || mirrored || tracks || nested;
    const root=enabled ? header.getRootNode() : null;
    const key = nested ? (active.space ? 'reserved' : 'nested') : tracks ? active.column+' '+tracks+' '+active.areas : '';
    if (root && (!balance || appliedTracks !== key)) {
      balance ??= new CSSStyleSheet();
      appliedTracks = key;
      if (nested) {
        // Allow either toolbar to borrow spare space on narrow windows.
        // CSS restores equal tracks as soon as both sides fit again.
        const grid = 'header > :has(> * > '+lights+'[data-inner-rail="'+railId+'"])';
        balance.replaceSync(grid+' {grid-template-columns:minmax(max-content,1fr) auto minmax(max-content,1fr) !important}'+
          (active.space ? grid+' > :last-child[data-tauri-drag-region] > div:empty:nth-last-child(2):has(+ div[data-tauri-decorum-tb]:empty) {display:none !important}' : ''));
      } else if (tracks) {
        const parent = 'header:has(> '+lights+'[data-parallel-rail="'+railId+'"])';
        const first = active.column === '-2' ? 1 : 2;
        const columns = parent+' {grid-template-columns:'+tracks+' !important}';
        balance.replaceSync(columns + (active.areas ?
          parent+' {grid-template-areas:'+active.areas+' !important}' :
          active.rails.map((_,i) => parent+' > :nth-child('+(i+1)+' of :not('+lights+'))'+
            ' {grid-column:'+(first+i)+' !important}').join('')));
      } else {
        const selector='header:has(> '+lights+'[data-balance-rail="'+railId+'"])';
        balance.replaceSync(selector+' {display:grid !important;grid-template-columns:minmax(max-content,1fr) minmax(0,max-content) minmax(max-content,1fr) !important}'+
          selector+' > :not('+lights+') {grid-column:2 !important}'+
          'header:has(> '+lights+'[data-mirror-rail="'+railId+'"]) {grid-template-columns:minmax(0,1fr) auto !important}'+
          'header:has(> '+lights+'[data-mirror-rail="'+railId+'"]) > :not('+lights+') {grid-column:1 !important}');
      }
    }
    if (nested && active.host.dataset.innerRail !== railId) active.host.dataset.innerRail=railId;
    if (tracks && active.host.dataset.parallelRail !== railId) active.host.dataset.parallelRail=railId;
    else if (!tracks) active?.host.removeAttribute('data-parallel-rail');
    if (scope && scope!==root) scope.adoptedStyleSheets=scope.adoptedStyleSheets.filter(sheet=>sheet!==balance);
    scope=root;
    if (scope && !scope.adoptedStyleSheets.includes(balance)) scope.adoptedStyleSheets.push(balance);
    if (active && centered && active.host.dataset.balanceRail!==railId) active.host.dataset.balanceRail=railId;
    else if (active && !centered) active.host.removeAttribute('data-balance-rail');
    if (active && mirrored && active.host.dataset.mirrorRail!==railId) active.host.dataset.mirrorRail=railId;
    else if (active && !mirrored) active.host.removeAttribute('data-mirror-rail');
  }
  // Some overlay hosts reserve the Windows controls twice: env() still
  // subtracts a fallback width after the native overlay has been removed.
  // Only override that specific inline declaration on a committed header.
  // Never rewrite the host's style, which may change during a theme commit.
  const widthKey = 'data-window-changer-overlay-width';
  let widthSheet, widthRoot, reservedWidth = '';
  function overlayWidth() {
    if (!manual || header.style.getPropertyPriority('width')) return '';
    const width = header.style.width;
    if (!/^env\(titlebar-area-width,\s*calc\(100(?:vw|%)\s+-\s+\d+(?:\.\d+)?px\)\)$/.test(width)) return '';
    // Only lift a matching overlay cap. Independent max-width constraints
    // belong to the application and must continue to win.
    return header.style.maxWidth === width && !header.style.getPropertyPriority('max-width') ?
      'paired:'+width : width;
  }
  function useWidth(width) {
    const root = width ? header.getRootNode() : null;
    if (widthRoot && widthRoot !== root) {
      widthRoot.adoptedStyleSheets = widthRoot.adoptedStyleSheets.filter(sheet => sheet !== widthSheet);
      if (header.getAttribute(widthKey) === railId) header.removeAttribute(widthKey);
      widthRoot = widthSheet = null;
    }
    const paired = width.startsWith('paired:');
    const changed = paired !== reservedWidth.startsWith('paired:');
    reservedWidth = width;
    if (!root) return true;
    // cloneNode(false) copies our previous marker during header replacement.
    // A new binding owns the clone, never reuse the predecessor's selector.
    const marker = header.getAttribute(widthKey);
    if (marker !== null && (!/^[1-9]\d*$/.test(marker) || Number(marker) > headerSequence)) return false;
    if (!widthSheet || changed) {
      widthSheet ??= new CSSStyleSheet();
      widthSheet.replaceSync('header['+widthKey+'="'+railId+'"] {width:100% !important;'+
        (paired ? 'max-width:100% !important;' : '')+'box-sizing:border-box !important}');
    }
    widthRoot = root;
    if (!root.adoptedStyleSheets.includes(widthSheet)) root.adoptedStyleSheets.push(widthSheet);
    if (marker !== railId) header.setAttribute(widthKey,railId);
    return true;
  }
  function read() {
    if (!header.isConnected || document.fullscreenElement || overlay?.visible ||
        (markerRequired && !header.hasAttribute('data-tauri-drag-region')) || header.closest('form,[contenteditable=true]') ||
        blockedAbove(header) || header.getAttribute('data-tauri-drag-region') === 'false') return;
    const state = resolve(header);
    if (!state || state.overlayRemoved !== true || typeof state.close !== 'function' ||
        names.some(name => state[name] != null && typeof state[name] !== 'function')) return;
    const width = overlayWidth();
    if (busy) {
      if (width !== reservedWidth) active?.cancelPress();
      if (!useWidth(width)) return;
    } else if (width !== reservedWidth) return;
    const rail = state.rail;
    const children = [...header.children].filter(item => item !== active?.host);
    if ([...header.childNodes].some(item => item.nodeType === 3 && item.textContent.trim())) return;
    const passThrough = getComputedStyle(header).pointerEvents === 'none';
    if (manual) {
      const multiple = Array.isArray(state.rails);
      if (multiple ? state.rails.length !== children.length ||
          children.some((child,i) => child !== state.rails[i]) :
          children.length !== 1 || children[0] !== rail) return;
      if (children.some(child => !(child instanceof HTMLElement) || child.localName === lights)) return;
      if (passThrough) return multiple ? shellHeader(header,getComputedStyle(header),children,state) : undefined;
      const label = children.some(child => child.matches(titleLabel) &&
        !['flex','grid'].includes(getComputedStyle(child).display)) ||
        multiple && children.some(child => child.matches(titleSpacer) &&
          getComputedStyle(child).flexGrow !== '0' && getComputedStyle(child).display === 'block');
      const actionsOnly = !label && header.matches('[data-window-titlebar="true"],[data-window-titlebar=""]') &&
        getComputedStyle(header).display === 'flex' && children.every(child => getComputedStyle(child).flexGrow === '0');
      if (label || actionsOnly || multiple) {
        if (scope) balance.disabled=true;
        try {
          return label || actionsOnly ? inlineLabelHeader(header,children,state,actionsOnly) :
            parallelHeader(header,getComputedStyle(header),children,state);
        } finally { if (scope) balance.disabled=false; }
      }
    }
    if (passThrough || !(rail instanceof HTMLElement) || children.length !== 1 || children[0] !== rail) return;
    // Inspect the current skin, including a change from a centered layout
    // to explicit columns. No intermediate geometry is supplied to Chromium.
    if (scope) balance.disabled=true;
    try {
      const style = getComputedStyle(header), inner = getComputedStyle(rail);
      if (style.writingMode !== 'horizontal-tb' || style.webkitAppRegion !== 'drag' ||
          !unshiftedTitle(header) || !fullWidth(header) ||
          !['grid','flex'].includes(inner.display) || inner.order !== '0' ||
          ['absolute','fixed'].includes(inner.position)) return;
      const space = manual && width ? reservedCell(rail,width) : undefined;
      // A flex item with hidden overflow uses a zero automatic minimum.
      // Keep the tab scroller inside its own rail, with the lights outside
      // the clip. Never shrink a visible-overflow toolbar on that assumption.
      const clipped = manual && width.startsWith('paired:') && inner.minWidth === 'auto' &&
        style.display === 'flex' && style.order === '0' && inner.display === 'flex' &&
        inner.overflowX === 'hidden' && inner.flexGrow !== '0' && inner.flexWrap === 'nowrap' &&
        ['row','row-reverse'].includes(inner.flexDirection) && inner.writingMode === 'horizontal-tb' &&
        inner.transform === 'none' && inner.translate === 'none' &&
        !inner.marginLeft.startsWith('-') && !inner.marginRight.startsWith('-');
      if (!clipped && inner.minWidth !== '0px' && !(space && inner.minWidth === 'auto')) return;
      if (manual && style.display === 'flex' && inner.display === 'grid' &&
          /^minmax\(0(?:px)?,\s*1fr\) auto minmax\(0(?:px)?,\s*1fr\)$/.test(
            rail.computedStyleMap?.().get('grid-template-columns')?.toString())) {
        if (inner.flexShrink === '0' || style.flexWrap !== 'nowrap' ||
            !['row','row-reverse'].includes(style.flexDirection)) return;
        const result = balancedCell(rail, inner, state, active?.host);
        if (result) {
          result.space = space;
          result.cssZoom = result.pocket.currentCSSZoom || 1;
        }
        // A plain three-cell grid has no inner flex slot. Keep the
        // grid intact as a single elastic sibling, as for other headers.
        // A reserved overlay spacer still requires the nested layout.
        if (result || space || rail.children.length !== 3 ||
            ![...rail.children].every(cell => cell.matches('div') &&
              getComputedStyle(cell).display === 'block' && getComputedStyle(cell).position === 'static' &&
              getComputedStyle(cell).gridArea === 'auto')) return result;
      }
      if (!clipped && inner.minWidth !== '0px') return;
      let column='', centered=false, mirrored=false;
      if (style.display === 'grid') {
        const middle=/^[\d.]+px [\d.]+px [\d.]+px$/.test(style.gridTemplateColumns) &&
          inner.gridColumnStart==='2' && ['auto','span 1'].includes(inner.gridColumnEnd) &&
          ['auto','1'].includes(inner.gridRowStart) && ['auto','span 1'].includes(inner.gridRowEnd);
        // A logical second column moves to the physical left in RTL.
        // Swap only the known elastic two-track template, never a custom
        // fixed-width business column. Leave the rail's own direction intact.
        if (manual && style.direction === 'rtl' && style.justifyContent !== 'center' &&
            leadingGridTrack({direction:'ltr',gridTemplateColumns:style.gridTemplateColumns,
                              gridTemplateRows:style.gridTemplateRows},inner,active)) {
          const tracks = header.computedStyleMap?.().get('grid-template-columns')?.toString();
          mirrored = /^auto minmax\(0(?:px)?,\s*1fr\)$/.test(tracks);
        }
        if (!middle && !mirrored && !leadingGridTrack(style,inner,active)) return;
        centered=style.justifyContent==='center';
        if (!centered && !['normal','stretch','space-between','left'].includes(style.justifyContent)) return;
        // Last explicit track in RTL, regardless of whether there are two
        // columns or the host supplies a third, balancing track.
        column=style.direction==='rtl' ? '-2' : '1';
      } else {
        if (style.display !== 'flex' || style.flexWrap !== 'nowrap' ||
            !['row','row-reverse'].includes(style.flexDirection) || inner.flexShrink === '0') return;
        // A single, non-growing rail is centered by these flex modes.
        // Let CSS balance the two outside tracks when the strip arrives.
        centered=inner.flexGrow==='0' && ['center','space-around','space-evenly'].includes(style.justifyContent);
        if (centered) column=style.direction==='rtl' ? '-2' : '1';
      }
      const reversed = (style.direction === 'rtl') !== (style.flexDirection === 'row-reverse');
      return {state, rail, column, centered, mirrored, clipped, order:column ? '0' : reversed ? '1' : '-1'};
    } finally {
      if (scope) balance.disabled=false;
    }
  }
  function release(keepWidth = false) {
    if (!keepWidth) useWidth('');
    if (!active) return;
    active.cancelPress();
    active.disconnect();
    setBalance(false);
    active.host.remove();
    active = undefined;
  }
  function invoke(host, event) {
    if (disposed || busy || active?.host !== host || !active.accept(event) ||
        blockedByModal(host) || !titleVisible(host)) return;
    const a = active, i = a.keys.indexOf(event.target);
    if (i < 0 || a.keys[i].disabled || !a.keys[i].isConnected) return;
    const current = read(), name = names[a.roles[i]];
    if (!current || !sameHeaderRails(current,a) || current.space !== a.space ||
        current.cssZoom !== a.cssZoom || current.clipped !== a.clipped || current.tracks !== a.tracks ||
        current.areas !== a.areas || current.placement !== a.placement || current.order !== host.style.order || current.column !== a.column || current.centered !== a.centered || current.mirrored !== a.mirrored ||
        (current.state.zoomFactor || 1) * (current.cssZoom || 1) !== a.zoomFactor || current.state.revision !== a.revision || current.state[name] !== a.buttons[i] ||
        current.state.disabled?.[name] || observer?.takeRecords().some(relevant)) return refresh();
    current.state[name]();
  }
  function refresh() {
    if (busy || disposed) return;
    busy = true;
    observer?.disconnect();
    try {
      const next = read();
      if (!next || disposed) return release();
      const {state, rail, rails, order, column, centered, mirrored, tracks} = next;
      const {pocket} = next;
      if (active && !sameHeaderRails(next,active)) {
        // A renderer may replace the label element or change actions in a commit.
        // Keep live keys and keyboard focus, cancel any old press.
        if (active.labelRow && next.labelRow && active.host.parentNode === header &&
            (active.rail === rail || active.actionsOnly || next.actionsOnly ||
             (manual && !active.rail.isConnected && rail.parentNode === header))) {
          active.cancelPress();
          active.rail = rail;
          active.rails = rails;
        } else release(true);
      }
      if (!active) {
        active = createLights({group:pocket || header, pocket, direct:true, rail, rails,
          shell:next.shell, labelRow:next.labelRow, declared:true}, order, invoke);
        if (next.shell) active.host.style.pointerEvents='auto';
        // Also stop the compatibility mouse event used by delegated drag handlers.
        active.host.addEventListener('mousedown', e => e.stopPropagation());
        if (rails) header.append(active.host);
        else if (pocket) {
          pocket.prepend(active.host);
        } else header.prepend(active.host);
      }
      const a = active;
      if (a.revision !== state.revision || a.host.style.order !== order || a.column !== column) a.cancelPress();
      if (a.centered !== centered || a.mirrored !== mirrored) a.cancelPress();
      a.mirrored=mirrored;
      a.centered=centered;
      if (a.tracks !== tracks || a.areas !== next.areas || a.placement !== next.placement) a.cancelPress();
      a.areas = next.areas;
      a.placement = next.placement;
      a.tracks = tracks;
      if (a.column !== column) {
        a.column = column;
        a.host.style.gridColumn = column;
        a.host.style.gridRow = column ? '1' : '';
      }
      if (pocket) {
        const align = getComputedStyle(pocket).justifyContent;
        const left = ['normal','stretch','flex-start','space-between'].includes(align) ? order === '-1' :
          align === 'flex-end' ? order === '1' : align === 'left';
        a.host.style.marginRight = left ? '0' : 'auto';
      }
      a.actionsOnly = next.actionsOnly;
      if (a.labelRow) a.host.style.marginRight = a.actionsOnly && order === '-1' ? '0px' : 'auto';
      if (a.space !== next.space || a.cssZoom !== next.cssZoom || a.clipped !== next.clipped) a.cancelPress();
      a.clipped = next.clipped;
      a.space = next.space;
      a.cssZoom = next.cssZoom;
      setBalance(centered, mirrored, tracks, !!pocket);
      scaleLights(a, (state.zoomFactor || 1) * (a.cssZoom || 1));
      if (a.labelRow) {
        // The label keeps its own page-scaled gutter. Count it only once.
        const inset = Math.max(0, 8 - parseFloat(getComputedStyle(header).paddingLeft) * a.zoomFactor);
        if (a.inset !== inset) {
          a.cancelPress();
          a.inset = inset;
          a.host.style.paddingInline = inset + 'px ' + (12 - inset) + 'px';
        }
      }
      a.revision = state.revision;
      a.host.style.order = order;
      const roles = [0,1,2].filter(i => state[names[i]]);
      reconcileKeys(a, {roles, buttons:roles.map(i => state[names[i]])});
      for (const [i,key] of a.keys.entries()) {
        const role = roles[i], disabled = !!state.disabled?.[names[role]];
        if (key.disabled !== disabled) a.cancelPress();
        key.disabled = disabled;
        key.setAttribute('aria-label', actions[role][1]);
      }
      if (a.shell && (getComputedStyle(a.host).pointerEvents!=='auto' ||
          getComputedStyle(a.host).webkitAppRegion!=='no-drag' || getComputedStyle(a.host).order!==order ||
          rails.some(node=>node.scrollWidth>node.clientWidth))) return release();
      if (a.clipped && (rail.scrollWidth > rail.clientWidth || header.scrollWidth > header.clientWidth ||
          header.scrollHeight > header.clientHeight || !titleVisible(a.host) || !lightsFit(a.host) ||
          getComputedStyle(a.host).order !== order || getComputedStyle(a.host).webkitAppRegion !== 'no-drag'))
        return release();
      if (a.space && getComputedStyle(a.space).display !== 'none') return release();
      if (pocket && (!titleVisible(a.host) || !lightsFit(a.host) ||
          header.scrollWidth > header.clientWidth || header.scrollHeight > header.clientHeight ||
          [...rail.children].some(cell => cell.scrollWidth > cell.clientWidth &&
            getComputedStyle(cell).overflowX === 'visible'))) return release();
      if (a.labelRow && (getComputedStyle(a.host).order !== order ||
          getComputedStyle(a.host).webkitAppRegion !== 'no-drag')) return release();
      if (rails && (header.scrollWidth > header.clientWidth || header.scrollHeight > header.clientHeight ||
          !titleVisible(a.host) || !lightsFit(a.host) ||
          a.areas && (getComputedStyle(header).gridTemplateAreas !== a.areas ||
            header.computedStyleMap().get('grid-template-columns').toString() !== tracks) ||
          rails.some((node,i) => node.scrollWidth > node.clientWidth && getComputedStyle(node).overflowX === 'visible' ||
            tracks && !a.areas && getComputedStyle(node).gridColumnStart !== String(i+(column === '-2' ? 1 : 2))))) return release();
      if (column && (!/^[\d.]+px$/.test(getComputedStyle(header).gridTemplateRows) ||
          getComputedStyle(a.host).gridColumnStart !== column ||
          (centered && getComputedStyle(rail).gridColumnStart !== '2') ||
          (mirrored && getComputedStyle(rail).gridColumnStart !== '1') ||
          header.scrollWidth > header.clientWidth)) release();
    } finally {
      busy = false;
      if (!manual && !disposed) {
        const attributes = {attributes:true, attributeFilter:['class','style','dir','hidden','inert','data-tauri-drag-region']};
        observer.observe(header, {...attributes, childList:true});
        // Watch the same rail through a skin change without a resize.
        for (const child of header.children)
          if (child !== active?.host) observer.observe(child, attributes);
        watchPath();
      }
    }
  }
  function dispose() {
    if (disposed) return;
    disposed = true;
    events.abort();
    disposePath?.();
    size?.disconnect();
    owners.delete(header);
    release();
  }
  owners.set(header, dispose);
  if (manual) {
    try { refresh(); } catch (error) { dispose(); throw error; }
    return {refresh, dispose, cancelPress:() => active?.cancelPress(),
      ready:() => !!active?.host.isConnected && active.roles.includes(0)};
  }
  size.observe(header);
  window.addEventListener('resize', changed, watch);
  document.addEventListener('fullscreenchange', refresh, watch);
  overlay?.addEventListener('geometrychange', refresh, watch);
  try { refresh(); } catch (error) { dispose(); throw error; }
  return {refresh, dispose};
}

// Electron source integration. The host supplies the final synchronous render
// methods, not an asynchronous data fetch or a framework's scheduling API.
const electronCommit = Symbol('Electron title commit');
const electronHosts = new WeakSet();
function wrapInstance(target, name, build, undo) {
  const prior = Object.getOwnPropertyDescriptor(target, name);
  const method = target[name];
  if (typeof method !== 'function') throw TypeError('Missing instance method ' + name);
  const wrapped = build(method);
  const options = prior && !prior.configurable ? {value:wrapped} :
    {value:wrapped, configurable:true, writable:true, enumerable:prior?.enumerable ?? false};
  Object.defineProperty(target, name, options);
  undo.push(() => {
    if (Object.getOwnPropertyDescriptor(target, name)?.value !== wrapped) return;
    if (prior) Object.defineProperty(target, name, prior);
    else delete target[name];
  });
}

// Only title controls created here can receive a presentation handoff.
// A native modal may disable its owner without calling JS setEnabled.
const presentationUpdates = new WeakMap();

// Main process only. Never show the native strip while waiting for the
// host's existing trusted renderer-ready handshake. No additional IPC.
export function createElectronTitleWindow(BrowserWindow, options = {}) {
  const source = {...options, frame:false, show:false};
  if (source.titleBarOverlay) source.titleBarStyle = 'hidden';
  const win = new BrowserWindow(source.titleBarOverlay ? withoutElectronOverlay(source) : source);
  const owner = options.modal ? options.parent : null;
  function updateOwner() {
    if (owner) presentationUpdates.get(owner)?.('modal');
  }
  function presentNative(method, args, name) {
    const result = method.apply(win, args);
    updateOwner();
    presentationUpdates.get(win)?.(name);
    return result;
  }
  function onPresentation(callback) {
    if (disposed || typeof callback !== 'function' || presentationUpdates.has(win))
      throw TypeError('Expected a single active title binding');
    presentationUpdates.set(win,callback);
    return () => {
      if (presentationUpdates.get(win) === callback) presentationUpdates.delete(win);
    };
  }
  let pending = options.show === false ? null : ['show', []];
  let ready = false, disposed = false, zoom = false, minimized = false, generation = 0;
  // Electron on Windows can make a hidden HWND visible on leaving
  // fullscreen or kiosk, without emitting show. Keep the native exit
  // until a presentation is authorized, even across a cancelled show.
  const nativeFull = win.isFullScreen;
  let exitMode, leaving;

  const undo = [];
  function dispose() {
    if (disposed) return;
    disposed = true;
    pending = exitMode = null;
    presentationUpdates.delete(win);
    win.removeListener('closed', dispose);
    for (const restore of undo.reverse()) restore();
  }
  // On Windows maximize() shows a hidden window and restore() can expose
  // it without even sending a show event. Commit only the final state, so
  // a startup sequence never displays an intermediate normal-size frame.
  function present(name, args) {
    if (name === 'hide') {
      pending = null;
      return;
    }
    if (name === 'unmaximize' && (!zoom || minimized)) return;
    if (name === 'maximize') zoom = true;
    if (name === 'unmaximize' || (name === 'restore' && !minimized)) zoom = false;
    if (minimized && name === 'show') zoom = false;
    minimized = name === 'minimize';
    if (minimized) pending = [name, args];
    else if (zoom && name !== 'showInactive') pending = ['maximize', []];
    else pending = name === 'showInactive' ? [name, args] : ['show', args];
  }
  try {
    for (const name of ['show','showInactive','hide','maximize','unmaximize','minimize','restore']) {
      if (typeof win[name] !== 'function' && !['show','showInactive','hide'].includes(name)) continue;
      wrapInstance(win, name, method => function(...args) {
        if (ready) {
          if (leaving) {
            leaving.request = [method, args, name];
            return;
          }
          if (exitMode && name !== 'hide') {
            const exit = exitMode;
            exitMode = null;
            const state = leaving = {};
            try { exit(); } finally { leaving = null; }
            // Windows finishes restoring *after* the leave callback. Apply
            // the last synchronous request once native placement has settled.
            if (disposed || win.isDestroyed()) return;
            if (!ready) {
              if (win.isVisible()) win.hide();
              return;
            }
            if (state.request) return presentNative(...state.request);
          }
          return presentNative(method, args, name);
        }
        present(name, args);
        if (name === 'hide') return method.apply(win, args);
      }, undo);
    }
    if (typeof nativeFull === 'function') {
      for (const name of ['setFullScreen','setKiosk']) {
        if (typeof win[name] !== 'function') continue;
        wrapInstance(win, name, method => function(...args) {
          if (args[0] === false && (!ready || exitMode) && nativeFull.call(win)) {
            exitMode = () => method.apply(win, args);
            return;
          }
          if (args[0] === true && exitMode) {
            exitMode = null;
            if (nativeFull.call(win)) return;
          }
          return method.apply(win, args);
        }, undo);
      }
      for (const name of ['isFullScreen','isKiosk']) {
        if (typeof win[name] === 'function')
          wrapInstance(win, name, method => function(...args) {
            return exitMode ? false : method.apply(win, args);
          }, undo);
      }
    }
    // The custom row owns all the buttons. An overlay skin refresh on
    // a frameless window would otherwise fail or bring back native keys.
    if (source.titleBarOverlay && typeof win.setTitleBarOverlay === 'function')
      wrapInstance(win, 'setTitleBarOverlay', () => () => {}, undo);
    if (owner) win.once('closed', updateOwner);
    win.once('closed', dispose);
  } catch (error) {
    dispose();
    win.destroy();
    throw error;
  }
  function commit(token) {
    if (disposed || token !== generation || win.isDestroyed()) return false;
    if (ready) return true;
    ready = true;
    const request = pending;
    pending = null;
    if (!request) return true;
    const [name, args] = request;
    // A hidden HWND retains its maximized placement across navigation.
    // showInactive preserves it without activation. To return to normal,
    // unmaximize alone already presents the window on Windows.
    if (name === 'show' || name === 'showInactive') {
      const placedZoom = win.isMaximized?.() ?? false;
      if (placedZoom !== zoom) {
        if (zoom) win.maximize();
        else win.unmaximize();
        return true;
      }
    }
    win[name](...args);
    return true;
  }
  return {win, dispose, onPresentation, ready:() => commit(0), deferShow() {
    // The host owns navigation. A replaced or cancelled document cannot
    // release a later page, even if the WebContents object is reused.
    if (disposed || win.isDestroyed() || win.isVisible() || win.isMinimized())
      throw Error('Expected a hidden Electron window before loading a title');
    if (ready) {
      zoom = win.isMaximized();
      minimized = false;
    }
    ready = false;
    const token = ++generation;
    return () => commit(token);
  }};
}

// Wrap only the constructor used by the host's trusted title windows.
// There is no global Electron patch and no window enumeration. Unrelated
// windows without an overlay keep their original constructor and options.
export function electronTitleConstructor(BrowserWindow, prepare) {
  if (typeof BrowserWindow !== 'function' || typeof prepare !== 'function')
    throw TypeError('Expected a window constructor and synchronous title registration');
  return new Proxy(BrowserWindow, {
    construct(target, args, newTarget) {
      const [options] = args;
      if (!options?.titleBarOverlay) return Reflect.construct(target, args, newTarget);
      function Construct(next) {
        return Reflect.construct(target, [next, ...args.slice(1)], newTarget);
      }
      return prepareElectronWindow(Construct, options, prepare);
    }
  });
}

function prepareElectronWindow(BrowserWindow, options, prepare) {
  const control = createElectronTitleWindow(BrowserWindow, options);
  const {win} = control;
  try {
    if (options.webContents && win.webContents !== options.webContents)
      throw Error('Electron child must retain its original WebContents');
    const result = prepare(control);
    if (typeof result?.then === 'function')
      throw TypeError('Register the title handshake synchronously');
    return win;
  } catch (error) {
    control.dispose();
    if (!win.isDestroyed()) win.destroy();
    throw error;
  }
}

// For an existing setWindowOpenHandler policy. Only the host can authorize
// a trusted child document. Electron supplies the merged preferences and the
// already-created WebContents, including the renderer's opener relationship.
export function electronTitleChild(BrowserWindow, decision, prepare) {
  if (decision?.action === 'deny') return decision;
  if (decision?.action !== 'allow' || decision.createWindow != null ||
      typeof BrowserWindow !== 'function' || typeof prepare !== 'function')
    throw TypeError('Expected an explicit allowance and one synchronous child factory');
  return {...decision, createWindow(options) {
    return prepareElectronWindow(BrowserWindow, options, prepare).webContents;
  }};
}

function workbenchSlot() {
  let root = document.body;
  for (const selector of workbenchPath) {
    if (!root) return null;
    const matches = [...root.children].filter(child => child.matches(selector));
    root = matches.length === 1 ? matches[0] : null;
  }
  return root;
}

// locate() resolves the current stable container after a render. Passing a
// getter also covers a new root or owned document without retaining old nodes.
export function installElectronTitle(renderer, locate, options = {}) {
  if (window !== window.top || !renderer || electronHosts.has(renderer) ||
      typeof locate !== 'function' && options.kind !== 'workbench')
    throw TypeError('Expected a top-level Electron title renderer and slot resolver');
  const {kind = 'dom', methods = ['render', 'refresh', 'applyTheme', 'layout']
    .filter(name => typeof renderer[name] === 'function')} = options;
  if (!['dom','workbench','auxiliary','canvas','header','drag','rail','reserved'].includes(kind) ||
      !Array.isArray(methods) || !methods.length ||
      methods.some(name => typeof name !== 'string' || name === 'constructor' || name === '__proto__'))
    throw TypeError('Expected a title kind and synchronous commit methods');
  const undo = [];
  const config = {...options, [electronCommit]:true, splitFamily:options.splitFamily ?? renderer};
  if (kind === 'drag') {
    config[tauriCommit] = true;
    config.resolveButtons ??= declaredWindowButtons;
  }
  let slot, binding, disposed = false, busy = false;
  let pendingView;
  function cancelViewport() {
    pendingView?.removeEventListener('resize', firstViewport);
    pendingView = undefined;
  }
  function firstViewport() {
    pendingView = undefined;
    if (!disposed) commit();
  }
  function release() {
    cancelViewport();
    const previous = binding;
    binding = slot = undefined;
    previous?.dispose();
  }
  function connect() {
    if (disposed) return;
    const next = kind === 'workbench' ? workbenchSlot() : locate();
    if (disposed) return;
    if (!next?.isConnected) return release();
    const view = next.ownerDocument.defaultView;
    if (kind === 'auxiliary' && (!view || view === window || view.top !== view ||
        view.opener !== window || view.document !== next.ownerDocument ||
        next.parentElement !== view.document.body || !(next instanceof HTMLElement) ||
        !next.matches('div[role=application]') ||
        view.document.body.querySelectorAll(':scope > div[role=application]').length !== 1))
      return release();
    // window.open() can return an owned document before it has a viewport.
    // A single resize is enough. Never observe a live, usable window.
    cancelViewport();
    if (!view || !next.ownerDocument.documentElement.clientWidth) {
      if (slot !== next) release();
      if (view) {
        pendingView = view;
        view.addEventListener('resize', firstViewport, {once:true});
      }
      return;
    }
    // A host can put this marker in the initial HTML to hide only the
    // pending title across a navigation. Measure and bind in the same task.
    if (next.firstElementChild) next.removeAttribute('data-window-changer-pending');
    if (slot === next) return binding.refresh();
    release();
    if (disposed) return;
    if (owners.has(next)) throw Error('Electron title slot is already bound');
    const current = kind === 'canvas' ? installCanvasTitleLayout(next, config) :
      kind === 'header' ? installElectronHeader(next, options.resolve, electronCommit) :
      kind === 'auxiliary' ? bindTitleLayout(next, config, view) : installPrimary(next, config);
    if (disposed) return current.dispose();
    binding = current;
    slot = next;
    if (kind !== 'canvas' && kind !== 'header') current.refresh();
  }
  function commit(method, args) {
    if (disposed) throw Error('Disposed Electron title');
    const outer = !busy;
    if (outer) {
      busy = true;
      binding?.cancelPress();
    }
    try {
      const result = method?.apply(renderer, args);
      if (typeof result?.then === 'function') throw TypeError('Commit title changes synchronously');
      return result;
    } finally {
      if (outer) {
        try { connect(); }
        catch (error) { release(); throw error; }
        finally { busy = false; }
      }
    }
  }
  function dispose() {
    if (disposed) return;
    disposed = true;
    for (const restore of undo.reverse()) restore();
    electronHosts.delete(renderer);
    release();
  }
  electronHosts.add(renderer);
  try {
    for (const name of new Set(methods))
      wrapInstance(renderer, name, method => (...args) => commit(method, args), undo);
    commit();
  } catch (error) { dispose(); throw error; }
  return {dispose, refresh:() => commit(), ready:() => !busy && !pendingView && !!binding?.ready()};
}
