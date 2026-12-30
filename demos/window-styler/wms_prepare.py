"""Prepare a private copy of a trusted, unpacked WMS theme for a local ActiveX host.

The host supplies an IWMPRemoteMediaServices script object with a loaded()
callback and a native rebar. No player is launched and no script is executed
during preparation. Never load scripts from untrusted themes.
"""
import argparse
from hashlib import sha256
from io import BytesIO
import shutil
from zipfile import ZipFile
from pathlib import Path
import re
import xml.etree.ElementTree as ET


def attr(node, name, default=''):
    return next((v for k, v in node.items() if k.lower() == name.lower()), default)


def set_attr(node, name, value):
    key = next((k for k in node.keys() if k.lower() == name.lower()), name)
    node.set(key, value)


def activation_callback(view):
    """Pass this callback to WmsViewActivation only for a compiled title group."""
    group, = (g for g in view.iter() if g.tag.lower() == 'buttongroup' and
              re.fullmatch(r'wcTitle[0-9]+_lights', attr(g, 'id')))
    name = attr(group, 'id')
    prefix = name[:-len('lights')]
    def images(event, states):
        code = ''.join(f"{name}.{key}='{prefix}{state}.bmp';"
                       for key, state in zip(('image', 'hoverImage', 'downImage'), states))
        if attr(view, event) != code:
            raise ValueError('Unexpected title appearance binding')
        return code
    active = images('onFocus', ('normal', 'hover', 'pressed'))
    inactive = images('onBlur', ('gray', 'grayHover', 'grayPressed'))
    return 'function(active){if(active){' + active + '}else{' + inactive + '}}'


def identifier(value):
    if not re.fullmatch(r'[A-Za-z_$][A-Za-z_$0-9]*', value):
        raise ValueError('Expected a script identifier')
    return value


def role(action, view_id):
    # Only expressions independent of event, this and local script variables
    # can be shared with the native host. Keep business actions untouched.
    for name in ('close', 'minimize'):
        if re.fullmatch(r'\s*view\.' + name + r'\s*\(\s*\)\s*;?\s*', action):
            return name
    save = (r"""\s*theme\.savePreference\s*\(\s*(['"])""" + re.escape(view_id) +
            r"""\1\s*,\s*(['"])false\2\s*\)\s*;\s*view\.close\s*\(\s*\)\s*;?\s*""")
    if re.fullmatch(save, action):
        return 'close'
    return None


def prepare(source, view_id, site, *, notify_close=False):
    """Return a new WMS document. The original click handlers stay intact."""
    view_id, site = identifier(view_id), identifier(site)
    root = ET.fromstring(source)
    if root.tag.lower() != 'theme':
        raise ValueError('Expected a WMS THEME')
    view, = (v for v in root if v.tag.lower() == 'view' and attr(v, 'id') == view_id)
    if attr(view, 'titleBar').lower() != 'false':
        raise ValueError('The view must declare a custom frame')
    used = {attr(e, 'id').casefold() for e in root.iter() if attr(e, 'id')}
    if site.casefold() in used:
        raise ValueError('The host object conflicts with a skin element')

    def reference(node, suffix):
        name = attr(node, 'id')
        if name:
            if sum(attr(e, 'id').casefold() == name.casefold() for e in view.iter()) != 1:
                raise ValueError('Ambiguous element id')
            return identifier(name)
        name = 'wcFrame' + suffix
        while name.casefold() in used:
            name += '_'
        used.add(name.casefold())
        node.set('id', name)
        return name

    start = attr(view, 'onLoad')
    if re.search(r'\.\s*loaded\s*\(', start):
        raise ValueError('View already has a load binding')
    grouped = {key for group in view.iter() if group.tag.lower() == 'buttongroup' for key in group}
    for node in view.iter():
        action = attr(node, 'onClick')
        if re.search(r'\bview\s*\.\s*(?:close|minimize|maximize|restore)\s*\(', action, re.I):
            if not role(action, view_id) or node not in grouped:
                raise ValueError('Unsupported window action')
    keys = {}
    for group in view.iter():
        if group.tag.lower() != 'buttongroup':
            continue
        for key in group:
            action = attr(key, 'onClick')
            command = role(action, view_id)
            if not command:
                continue
            if key.tag.lower() != 'buttonelement' or command in keys:
                raise ValueError('Window command must have one unambiguous button')
            keys[command] = group, key, action
    if 'close' not in keys:
        raise ValueError('Missing a supported close command')
    group = keys['close'][0]
    if any(g is not group for g, _, _ in keys.values()):
        raise ValueError('Split button groups need separate host bindings')
    if group in view:
        if len(group) <= len(keys) or not attr(view, 'backgroundImage'):
            raise ValueError('Shared buttons require the view background and business elements')
        part = view
    else:
        part, = (p for p in view if p.tag.lower() == 'subview' and group in p)
        if len(part) != 1 or len(group) != 1 or len(keys) != 1:
            raise ValueError('A dedicated close subview cannot contain business elements')
    args = [reference(part, 'Part'), reference(group, 'Group')]
    for name in ('close', 'minimize'):
        if name in keys:
            _, key, action = keys[name]
            if notify_close and name == 'close':
                # Only a dedicated control owns the outer host window. Both
                # paths must notify it after the original script has returned.
                action += ";" + site + ".closed('" + view_id + "');"
                set_attr(key, 'onClick', action)
            args += [reference(key, name.title()), 'function(){' + action + '}']
    # Register once per view load, after the skin has initialized its controls.
    # The fallback keeps its own action, including any host notification.
    set_attr(view, 'onLoad', (start + '\n;' if start else '') +
             site + '.loaded(' + ','.join(args) + ');')
    return ET.tostring(root, encoding='utf-16', xml_declaration=False)


def bind_toggle(source, primary, site, button, target, *, restore_owned=False):
    """Notify a local host after an explicitly mapped preference toggle."""
    primary, site, button, target = map(identifier, (primary, site, button, target))
    root = ET.fromstring(source)

    def unique(nodes, name):
        matches = [v for v in nodes if attr(v, 'id').casefold() == name.casefold()]
        if len(matches) != 1 or attr(matches[0], 'id') != name:
            raise ValueError('Expected one exact id: ' + name)
        return matches[0]

    views = [v for v in root if v.tag.lower() == 'view']
    parent, child = unique(views, primary), unique(views, target)
    if parent is child or any(site + '.loaded(' not in attr(v, 'onLoad') for v in (parent, child)):
        raise ValueError('Expected two distinct registered views')
    key = unique(parent.iter(), button)
    action = attr(key, 'onClick')
    if (key.tag.lower() != 'buttonelement' or
            not any(key in g for g in parent.iter() if g.tag.lower() == 'buttongroup') or
            not re.fullmatch(r'\s*[A-Za-z_$][A-Za-z_$0-9]*\s*\(\s*\)\s*;?\s*', action)):
        raise ValueError('Expected a single named toggle call on a business button')
    # The two local ActiveX controls may use independent preferences.
    # Invoke the final argument only after the owned view closes.
    name = "'" + target + "'"
    read = 'theme.loadPreference(' + name + ')'
    report = site + '.viewChanged(' + name + ',' + read + ',function(){theme.savePreference(' + name + ",'false');});"
    set_attr(key, 'onClick', action + ';' + report)
    if restore_owned:
        # Only request windows actually saved as open. A missing preference
        # must not synthesize a close. The native host checks for existing
        # views after the skin's own onLoad / openView calls return.
        set_attr(parent, 'onLoad', attr(parent, 'onLoad') +
                 "if(" + read + "=='true'){" + report + "}")
    return ET.tostring(root, encoding='utf-16', xml_declaration=False)


def primary_view(source, view_id):
    """Select the initial VIEW for a separate local control, retaining siblings."""
    identifier(view_id)
    root = ET.fromstring(source)
    if root.tag.lower() != 'theme' or any(v.tag.lower() != 'view' for v in root):
        raise ValueError('Expected a theme containing only views')
    matches = [v for v in root if attr(v, 'id').casefold() == view_id.casefold()]
    if len(matches) != 1 or attr(matches[0], 'id') != view_id:
        raise ValueError('Expected one exact view id')
    root.remove(matches[0])
    root.insert(0, matches[0])
    return ET.tostring(root, encoding='utf-16', xml_declaration=False)


def preference_switches(script):
    """Recognize a complete, side-effect-limited preference switch in a reviewed script."""
    # Keep quoted strings opaque and ignore comment text, including fake functions.
    if len(script) > 2 * 1024**2:
        raise ValueError('Script too large for discovery')
    text = script.decode('utf-16' if script.startswith((b'\xff\xfe', b'\xfe\xff')) else 'utf-8-sig')
    token = re.compile(r"""//[^\r\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|[a-zA-Z_$][\w$]*|[0-9]+|!=|\S""", re.S)
    tokens = [m.group() for m in token.finditer(text) if not m.group().startswith(('//', '/*'))]
    result = {}
    depth = 0
    for i, word in enumerate(tokens):
        if word == '{':
            depth += 1
        elif word == '}':
            depth -= 1
        if depth or word != 'function' or i+1 >= len(tokens):
            continue
        name = tokens[i+1]
        if name in result:
            raise ValueError('Duplicate script function: ' + name)
        # Repeated names are rejected even if only one body matches.
        result[name] = None
        body = ' '.join(tokens[i+2:i+85])
        match = re.match(
            r"""\( \) \{ var (?P<var>[A-Za-z_$][\w$]*) ; (?P=var) = theme \. loadPreference \( """
            r"""(?P<q>['"])(?P<view>[A-Za-z_$][\w$]*)(?P=q) \) ; if \( (?P=var) != (?:'true'|"true") \) \{ """
            r"""theme \. savePreference \( (?P=q)(?P=view)(?P=q) , (?:'true'|"true") \) ; """
            r"""theme \. (?:openViewRelative \( (?P=q)(?P=view)(?P=q) , (?:- )?\d+ , (?:- )?\d+|openView \( (?P=q)(?P=view)(?P=q)) \) ; \} else \{ """
            r"""theme \. savePreference \( (?P=q)(?P=view)(?P=q) , (?:'false'|"false") \) ; """
            r"""theme \. closeView \( (?P=q)(?P=view)(?P=q) \) ; \} \}(?: |$)""", body)
        if match:
            result[name] = match['view']
    if depth:
        raise ValueError('Unbalanced script')
    return result


def discover_views(markup, files):
    """Find a primary view and all directly owned preference-driven views."""
    root = ET.fromstring(markup)
    if root.tag.lower() != 'theme' or not len(root) or len(root) > 32:
        raise ValueError('Expected a flat theme with 1 to 32 views')
    views = {}
    main = []
    for view in root:
        name = identifier(attr(view, 'id'))
        if view.tag.lower() != 'view' or name.casefold() in views or attr(view, 'titleBar').lower() != 'false':
            raise ValueError('Expected unique custom views')
        views[name.casefold()] = name
        actions = [attr(e, 'onClick') for e in view.iter() if e.tag.lower() == 'buttonelement']
        closes = [action for action in actions if role(action, name) == 'close']
        if len(closes) != 1:
            raise ValueError('Expected one close action per view')
        # Owned views must clear their own preference before closing.
        # This also distinguishes a close-only parent from close-only children.
        if len(root) == 1 or 'savePreference' not in closes[0]:
            main.append(view)
        elif any(role(action, name) == 'minimize' for action in actions):
            raise ValueError('Unexpected minimize command on an owned palette')
    if len(main) != 1:
        raise ValueError('No unique primary view')
    parent = main[0]
    primary = attr(parent, 'id')
    owned = set(views.values()) - {primary}
    toggles = []
    if owned:
        scripts = [v.strip() for v in attr(parent, 'scriptFile').split(';') if v.strip().lower().endswith('.js')]
        if len(scripts) != 1 or scripts[0] not in files:
            raise ValueError('Expected one local primary script')
        switches = preference_switches(files[scripts[0]])
        for button in parent.iter():
            action = re.fullmatch(r'\s*([A-Za-z_$][\w$]*)\s*\(\s*\)\s*;?\s*', attr(button, 'onClick'))
            target = switches.get(action[1]) if action else None
            if target:
                toggles.append((identifier(attr(button, 'id')), target))
        if len(toggles) != len(owned) or {target for _, target in toggles} != owned:
            raise ValueError('Each owned view requires a unique preference switch')
    return [primary, *(name for name in views.values() if name != primary)], primary, toggles


def private_views(source, output, digest, views, primary, site, toggles=(), *, restore_owned=False):
    """Expand one reviewed, flat WMZ into private entry points. Never run its code."""
    source, output = Path(source), Path(output)
    if output.exists() or output.is_symlink():
        raise FileExistsError(output)
    if source.stat().st_size > 64 * 1024**2:
        raise ValueError('Archive too large')
    data = source.read_bytes()
    if sha256(data).hexdigest() != digest.lower():
        raise ValueError('WMZ differs from the reviewed input')
    files = {}
    names = set()

    def add(name, content):
        if (not re.fullmatch(r'[A-Za-z0-9_$-]+[.](?:bmp|png|jpg|gif|js|wms)', name, re.ASCII | re.I)
                or re.fullmatch(r'(?:con|prn|aux|nul|com[0-9]|lpt[0-9])[.].+', name, re.I)
                or name.casefold() in names):
            raise ValueError('Unsafe or duplicate resource name: ' + name)
        names.add(name.casefold())
        files[name] = content

    with ZipFile(BytesIO(data)) as skin:
        items = skin.infolist()
        if len(items) > 2048 or sum(item.file_size for item in items) > 128 * 1024**2:
            raise ValueError('Too many or oversized resources')
        for item in items:
            if item.orig_filename != item.filename or item.flag_bits & 1:
                raise ValueError('Ambiguous or encrypted resource')
            add(item.filename, skin.read(item))
    document, = (name for name in files if name.lower().endswith('.wms'))
    markup = files.pop(document)
    if views is None:
        if primary is not None or toggles:
            raise ValueError('Automatic and manual bindings cannot be combined')
        views, primary, toggles = discover_views(markup, files)
    views = [identifier(name) for name in views]
    identifier(site)
    targets = set(views) - {primary}
    toggles = list(toggles)
    if restore_owned and not toggles:
        raise ValueError("Restoring views requires registered toggles")
    if primary not in views or len(set(v.casefold() for v in views)) != len(views):
        raise ValueError('Expected unique views including the primary')
    if any(target not in targets for _, target in toggles) or len({target for _, target in toggles}) != len(toggles):
        raise ValueError('Each toggle must identify a different owned view')
    for first in views:
        result = markup
        for name in views:
            result = prepare(result, name, site, notify_close=name == first and first != primary)
        if first == primary:
            for button, target in toggles:
                result = bind_toggle(result, first, site, button, target, restore_owned=restore_owned)
        add(first + '.wms', primary_view(result, first))
    # Do all validation before creating the directory. Never clean up a
    # preexisting path or allow one invocation to replace another's files.
    output.mkdir(mode=0o700)
    try:
        for name, content in files.items():
            with (output / name).open('xb') as stream:
                stream.write(content)
    except BaseException:
        shutil.rmtree(output)
        raise
    return {name: output / (name + '.wms') for name in views}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--wmz-sha256', help='Reviewed WMZ hash. Output must be a new private directory')
    parser.add_argument('--discover-views', action='store_true', help='Detect local WMZ views and paired preference switches')
    parser.add_argument('--view', action='append', help='View ID, repeat for additional views')
    parser.add_argument('--site', required=True)
    parser.add_argument('--primary-view', help='Start a dedicated local control with this registered view')
    parser.add_argument('--notify-toggle', nargs=2, metavar=('BUTTON', 'VIEW'), action='append',
                        help='Report an owned view preference after its original toggle command')
    parser.add_argument('--notify-close', action='store_true',
                        help='Call site.closed(viewId) after the primary view close script')
    parser.add_argument('--restore-owned', action='store_true',
                        help='Report saved open views after the primary view loads')
    args = parser.parse_args()
    if args.discover_views:
        if not args.wmz_sha256 or args.view or args.primary_view or args.notify_toggle or args.notify_close:
            parser.error('--discover-views requires a reviewed WMZ and no manual mappings')
        paths = private_views(args.source, args.output, args.wmz_sha256, None, None, args.site,
                              restore_owned=args.restore_owned)
        print('Primary:', next(iter(paths)))
        print('Prepared', len(paths), 'private views:', ', '.join(paths))
        return
    if not args.view:
        parser.error('Specify --view or --discover-views')
    if args.restore_owned and not args.notify_toggle:
        parser.error('--restore-owned requires --notify-toggle')
    if any(target not in args.view for _, target in args.notify_toggle or ()):
        parser.error('Each --notify-toggle target must also be registered with --view')
    if args.notify_toggle and not args.primary_view:
        parser.error('--notify-toggle requires --primary-view')
    if args.notify_close and not args.primary_view:
        parser.error('--notify-close requires a dedicated --primary-view')
    if args.primary_view is not None and args.primary_view not in args.view:
        parser.error('The primary view must also be registered with --view')
    if args.wmz_sha256 is not None:
        if not args.primary_view or args.notify_close:
            parser.error('WMZ requires --primary-view and sets owned close notifications automatically')
        private_views(args.source, args.output, args.wmz_sha256, args.view, args.primary_view,
                      args.site, args.notify_toggle or (), restore_owned=args.restore_owned)
        return
    if args.source.resolve().parent != args.output.resolve().parent or args.output.suffix.lower() != '.wms':
        parser.error('Place a new .wms beside the source in the private working directory')
    data = args.source.read_bytes()
    for name in args.view:
        data = prepare(data, name, args.site, notify_close=args.notify_close and name == args.primary_view)
    for button, target in args.notify_toggle or ():
        data = bind_toggle(data, args.primary_view, args.site, button, target, restore_owned=args.restore_owned)
    if args.primary_view is not None:
        data = primary_view(data, args.primary_view)
    with args.output.open('xb') as out:
        out.write(data)


if __name__ == '__main__':
    main()
