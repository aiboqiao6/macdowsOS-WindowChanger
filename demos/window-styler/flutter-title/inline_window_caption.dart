// For an existing full-width window_manager 0.3.9 or 0.5.1 WindowCaption.
// Called by Flutter as part of the caption's own build. Never installs an
// overlay, changes native window styles, or creates a second title bar.
import 'dart:ui' show FlutterView, ViewFocusEvent, ViewFocusState;

import 'package:flutter/foundation.dart' show ValueListenable;
import 'package:flutter/services.dart'
    show HardwareKeyboard, KeyDownEvent, KeyEvent, LogicalKeyboardKey;
import 'package:flutter/widgets.dart';
import 'package:window_manager/window_manager.dart';

// Match the stock PNG and vector templates exactly. Custom icons stay stock.
enum _Icons {
  png(
    'images/ic_chrome_minimize.png',
    'images/ic_chrome_close.png',
    'images/ic_chrome_maximize.png',
    'images/ic_chrome_unmaximize.png',
  ),
  vector(
    'icon_chrome_minimize',
    'icon_chrome_close',
    'icon_chrome_maximize',
    'icon_chrome_unmaximize',
  );

  const _Icons(this.minimize, this.close, this.maximize, this.restore);
  final String minimize, close, maximize, restore;
}

/// Optional window lifetime for hosts that replace the entire title subtree.
/// Open once per window_manager engine before showing the window. Pass the
/// same session to the new caption after navigation, and dispose on teardown.
class InlineCaptionSession with WindowListener {
  InlineCaptionSession._() {
    windowManager.addListener(this);
  }

  bool? _zoom;
  int _revision = 0;
  bool _disposed = false;

  static Future<InlineCaptionSession> open() async {
    final session = InlineCaptionSession._();
    try {
      final zoom = await windowManager.isMaximized();
      // A window event can arrive while the initial request is in flight.
      if (session._revision == 0) session._zoom = zoom;
      return session;
    } catch (_) {
      session.dispose();
      rethrow;
    }
  }

  @override
  void onWindowMaximize() => _remember(true);

  @override
  void onWindowUnmaximize() => _remember(false);

  void _remember(bool value) {
    _revision++;
    _zoom = value;
  }

  void dispose() {
    if (_disposed) return;
    _disposed = true;
    windowManager.removeListener(this);
  }
}

class InlineWindowCaption extends WindowCaption {
  const InlineWindowCaption({
    super.key,
    super.title,
    super.backgroundColor,
    super.brightness,
    this.lights = true,
    this.session,
    this.viewActions,
  }) : assert(session == null || viewActions == null);

  final bool lights;
  final InlineCaptionSession? session;

  /// Supply only commands bound to this view. Never share the default
  /// window_manager dispatcher with another native window.
  final ValueListenable<ViewCaptionActions>? viewActions;

  @override
  StatefulElement createElement() => _CaptionElement(this);
}

class _CaptionElement extends StatefulElement {
  _CaptionElement(InlineWindowCaption super.widget);

  InlineCaptionSession? _local;

  @override
  void unmount() {
    _local?.dispose();
    super.unmount();
  }

  @override
  Widget build() {
    // Keep WindowCaption's own State, window events, decoration and commands.
    // The upstream build is invoked once. The two control sets are mutually
    // exclusive in the resulting widget tree, including hit testing and focus.
    final original = super.build();
    // Both supported plugins bind their unqualified commands to GetView(),
    // the engine's implicit view. A second view can own a different HWND.
    final view = View.of(this);
    final caption = widget as InlineWindowCaption;
    final scoped = caption.viewActions;
    if (scoped != null ||
        view.viewId != view.platformDispatcher.implicitView?.viewId) {
      _local?.dispose();
      _local = null;
      if (scoped == null) return original;
    }
    if (original is! DecoratedBox || original.child is! Row) return original;
    final row = original.child! as Row;
    final parts = row.children;
    if (row.mainAxisSize != MainAxisSize.max ||
        row.mainAxisAlignment != MainAxisAlignment.start ||
        row.crossAxisAlignment != CrossAxisAlignment.center ||
        row.spacing != 0 ||
        parts.length != 4) {
      return original;
    }
    final title = parts.first;
    final minimize = parts[1];
    final maximize = parts[2];
    final close = parts.last;
    if (title is! Expanded ||
        title.child is! DragToMoveArea ||
        minimize is! WindowCaptionButton ||
        maximize is! FutureBuilder<bool> ||
        close is! WindowCaptionButton) {
      return original;
    }
    final icons = minimize.iconName == _Icons.png.minimize
        ? _Icons.png
        : _Icons.vector;
    if (minimize.iconName != icons.minimize || close.iconName != icons.close) {
      return original;
    }
    final enabled = caption.lights;
    if (scoped != null) {
      // The stock build has already started its read-only status query.
      // Consume that future, but never use the implicit window's result or
      // any of its callbacks for this view.
      final child = _ViewRow(original, scoped, enabled, caption.brightness);
      return FutureBuilder<bool>(
        future: maximize.future,
        builder: (_, _) => child,
      );
    }
    final shared = caption.session;
    if (shared != null && !shared._disposed) {
      _local?.dispose();
      _local = null;
    } else {
      _local ??= InlineCaptionSession._();
    }
    final session = _local ?? shared!;
    final revision = session._revision;
    // Keep the same keyed FutureBuilder at the Row level, including when
    // reverting to stock controls. Flutter retains its last resolved state
    // while the plugin's next isMaximized() result is pending.
    final zoom = FutureBuilder<bool>(
      key: const ValueKey('window_manager.zoom'),
      future: maximize.future,
      initialData: session._zoom ?? maximize.initialData,
      builder: (context, state) {
        // The plugin owns the query. Ignore a stale result after a newer
        // window notification, including while the old row is being retired.
        if (state.connectionState == ConnectionState.done &&
            state.hasData &&
            revision == session._revision &&
            !session._disposed) {
          session._zoom = state.data;
        } else if (session._zoom != null) {
          state = AsyncSnapshot<bool>.withData(
            state.connectionState,
            session._zoom!,
          );
        }
        final control = maximize.builder(context, state);
        if (!enabled ||
            control is! WindowCaptionButton ||
            (control.iconName != icons.maximize &&
                control.iconName != icons.restore)) {
          return control;
        }
        return _Light(
          session,
          control,
          control.iconName == icons.maximize ? 'Maximize' : 'Restore',
          _LampSlot.zoom,
          zoomRevision: session._revision,
        );
      },
    );
    // Key the unchanged Expanded subtree. An index alone cannot keep its
    // state when Flutter replaces both ends of the row in the same build.
    return DecoratedBox(
      key: original.key,
      decoration: original.decoration,
      position: original.position,
      child: Row(
        key: row.key,
        // Only the flex order is physical. The title and drag subtree keep
        // the inherited text direction, keyboard semantics and focus.
        textDirection: enabled ? TextDirection.ltr : row.textDirection,
        verticalDirection: row.verticalDirection,
        textBaseline: row.textBaseline,
        children: [
          if (enabled) ...[
            const SizedBox(width: 8),
            _Light(session, close, 'Close', _LampSlot.close),
            _Light(session, minimize, 'Minimize', _LampSlot.minimize),
            zoom,
          ],
          KeyedSubtree(key: const ValueKey(_CaptionElement), child: title),
          if (!enabled) ...[minimize, zoom, close],
        ],
      ),
    );
  }
}

/// A host dispatcher bound to a single Flutter view. Publish a new instance
/// whenever a command, its target, or its availability changes.
class ViewCaptionActions extends PaintedCaptionActions {
  const ViewCaptionActions({
    required super.viewId,
    required super.close,
    required this.startDragging,
    super.minimize,
    super.zoom,
    super.maximized,
  });
  final VoidCallback startDragging;
}

class _ViewRow extends StatefulWidget {
  const _ViewRow(this.original, this.actions, this.lights, this.brightness);
  final DecoratedBox original;
  final ValueListenable<ViewCaptionActions> actions;
  final bool lights;
  final Brightness? brightness;

  @override
  State<_ViewRow> createState() => _ViewRowState();
}

class _ViewRowState extends State<_ViewRow> {
  int revision = 0;
  final titleKey = GlobalKey();

  void invalidate() => setState(() => revision++);

  @override
  void initState() {
    super.initState();
    widget.actions.addListener(invalidate);
  }

  @override
  void didUpdateWidget(_ViewRow oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (!identical(oldWidget.actions, widget.actions)) {
      oldWidget.actions.removeListener(invalidate);
      widget.actions.addListener(invalidate);
      revision++;
    }
    if (oldWidget.lights != widget.lights ||
        oldWidget.brightness != widget.brightness) {
      revision++;
    }
  }

  @override
  void dispose() {
    widget.actions.removeListener(invalidate);
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final spec = widget.actions.value;
    final original = widget.original;
    // Never expose the plugin's implicit-view callbacks when a host
    // temporarily publishes another view's snapshot. Keep the title usable
    // and the stock controls inert until this view has commands again.
    final matches = View.of(context).viewId == spec.viewId;
    final row = original.child! as Row;
    final title = row.children.first as Expanded;
    final drag = title.child as DragToMoveArea;
    final epoch = revision;
    final lightMode = widget.lights && matches;
    final brightness = widget.brightness;
    VoidCallback guarded(VoidCallback command) => () {
      if (matches &&
          mounted &&
          epoch == revision &&
          identical(widget.actions.value, spec)) {
        command();
      }
    };
    final close = guarded(spec.close);
    final minimize = spec.minimize == null ? null : guarded(spec.minimize!);
    final zoom = spec.zoom == null ? null : guarded(spec.zoom!);
    final move = guarded(spec.startDragging);
    final role = spec.maximized ? 'Restore' : 'Maximize';
    // Release old recognizers, including a pending double-click, but keep
    // the title's original input, focus and business controls mounted.
    return DecoratedBox(
      key: original.key,
      decoration: original.decoration,
      position: original.position,
      child: Row(
        key: row.key,
        textDirection: lightMode ? TextDirection.ltr : row.textDirection,
        verticalDirection: row.verticalDirection,
        textBaseline: row.textBaseline,
        children: [
          if (lightMode) ...[
            const SizedBox(width: 8),
            _Lamp('Close', _LampSlot.close, close, (epoch, 'close')),
            if (minimize != null)
              _Lamp('Minimize', _LampSlot.minimize, minimize, (epoch, 'min')),
            if (zoom != null) _Lamp(role, _LampSlot.zoom, zoom, (epoch, role)),
          ],
          Expanded(
            key: const ValueKey(_ViewRow),
            flex: title.flex,
            child: GestureDetector(
              key: ValueKey(epoch),
              behavior: HitTestBehavior.translucent,
              onPanStart: matches ? (_) => move() : null,
              onDoubleTap: matches ? zoom : null,
              child: KeyedSubtree(key: titleKey, child: drag.child),
            ),
          ),
          if (!lightMode) ...[
            if (!matches || minimize != null)
              WindowCaptionButton.minimize(
                key: ValueKey((epoch, 'min')),
                brightness: brightness,
                onPressed: matches ? minimize : null,
              ),
            if (!matches || zoom != null)
              matches && spec.maximized
                  ? WindowCaptionButton.unmaximize(
                      key: ValueKey((epoch, role)),
                      brightness: brightness,
                      onPressed: zoom,
                    )
                  : WindowCaptionButton.maximize(
                      key: ValueKey((epoch, role)),
                      brightness: brightness,
                      onPressed: matches ? zoom : null,
                    ),
            WindowCaptionButton.close(
              key: ValueKey((epoch, 'close')),
              brightness: brightness,
              onPressed: matches ? close : null,
            ),
          ],
        ],
      ),
    );
  }
}

class _Light extends StatelessWidget {
  const _Light(
    this.session,
    this.source,
    this.label,
    this.slot, {
    this.zoomRevision,
  });

  final InlineCaptionSession session;
  final WindowCaptionButton source;
  final String label;
  final _LampSlot slot;
  final int? zoomRevision;

  @override
  Widget build(BuildContext context) {
    // All input paths use the current caption. Window events can change the
    // zoom command before the next build replaces its recognizer.
    final original = source.onPressed;
    final VoidCallback? action = original == null
        ? null
        : () {
            if (!context.mounted ||
                !identical(context.widget, this) ||
                session._disposed ||
                (zoomRevision != null && session._revision != zoomRevision)) {
              return;
            }
            original();
          };
    return _Lamp(label, slot, action, (
      session,
      label,
      zoomRevision,
      source.brightness,
    ));
  }
}

// Window capabilities may change the order and number of siblings. Keep
// the keyboard focus with its command, never with its former row index.
// Maximize and restore share focus, but not an in-flight pointer gesture.
enum _LampSlot {
  close(Color(0xffff5f57)),
  minimize(Color(0xffffbd2e)),
  zoom(Color(0xff28c840));

  const _LampSlot(this.color);
  final Color color;
}

class _Lamp extends StatelessWidget {
  _Lamp(this.label, this.slot, this.command, this.pressIdentity)
    : super(key: ValueKey(slot));

  final String label;
  final _LampSlot slot;
  final VoidCallback? command;
  final Object pressIdentity;

  @override
  Widget build(BuildContext context) {
    final invoke = command;
    final action = invoke == null
        ? null
        : () {
            if (context.mounted && identical(context.widget, this)) invoke();
          };
    return Semantics(
      label: label,
      button: true,
      enabled: action != null,
      onTap: action,
      child: ExcludeSemantics(
        child: FocusableActionDetector(
          enabled: action != null,
          mouseCursor: action == null
              ? SystemMouseCursors.basic
              : SystemMouseCursors.click,
          actions: {
            if (action != null)
              ActivateIntent: CallbackAction<ActivateIntent>(
                onInvoke: (_) {
                  action();
                  return null;
                },
              ),
          },
          child: _LampVisual(
            slot, action,
            ValueKey((pressIdentity, Directionality.maybeOf(context))),
          ),
        ),
      ),
    );
  }
}

// Keep view focus across command revisions. A role replacement cancels
// only the pointer gesture owned by the old command.
class _LampVisual extends StatefulWidget {
  const _LampVisual(this.slot, this.action, this.gestureKey);
  final _LampSlot slot;
  final VoidCallback? action;
  final Key gestureKey;

  @override
  State<_LampVisual> createState() => _LampVisualState();
}

class _LampVisualState extends State<_LampVisual> with WidgetsBindingObserver {
  bool focused = true, hot = false, down = false;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
  }

  @override
  void didUpdateWidget(_LampVisual oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.gestureKey != widget.gestureKey) down = false;
  }

  @override
  void didChangeViewFocus(ViewFocusEvent event) {
    if (event.viewId == View.of(context).viewId) {
      setState(() {
        focused = event.state == ViewFocusState.focused;
        if (!focused) down = false;
      });
    }
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (WidgetsBinding.instance.platformDispatcher.views.length == 1) {
      setState(() {
        focused = state == AppLifecycleState.resumed;
        if (!focused) down = false;
      });
    }
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final enabled = widget.action != null;
    final color = !enabled ? const Color(0xff969696) :
        focused ? widget.slot.color : const Color(0xffb5b5b5);
    return MouseRegion(
      onEnter: (_) => setState(() => hot = true),
      onExit: (_) => setState(() => hot = false),
      child: _LampPress(
        key: widget.gestureKey,
        onTap: widget.action,
        onDown: (value) => setState(() => down = value),
        child: SizedBox(
          width: 20,
          height: 24,
          child: Center(
            child: FittedBox(
              fit: BoxFit.scaleDown,
              child: DecoratedBox(
                decoration: BoxDecoration(
                  color: down && enabled ? Color.alphaBlend(const Color(0x3a000000), color) : color,
                  shape: BoxShape.circle,
                ),
                child: CustomPaint(
                  size: const Size.square(12),
                  painter: enabled && (hot || down) ? _Mark(widget.slot) : null,
                ),
              ),
            ),
          ),
        ),
      ),
    );
  }
}

class _Mark extends CustomPainter {
  const _Mark(this.slot);
  final _LampSlot slot;

  @override
  void paint(Canvas canvas, Size size) {
    final paint = Paint()..color = const Color(0xff4c3f31)..strokeWidth = 1.3;
    final diagonal = slot == _LampSlot.close ? 3.0 : 0.0;
    canvas.drawLine(Offset(3, 6 - diagonal), Offset(9, 6 + diagonal), paint);
    if (slot != _LampSlot.minimize) {
      canvas.drawLine(Offset(6 + diagonal, 3), Offset(6 - diagonal, 9), paint);
    }
  }

  @override
  bool shouldRepaint(_Mark oldDelegate) => oldDelegate.slot != slot;
}

// A view can lose focus and regain it before the next frame. Invalidate
// the pointer synchronously without touching keyboard or semantics actions.
class _LampPress extends StatefulWidget {
  const _LampPress({super.key, required this.onTap, required this.child, required this.onDown});
  final ValueChanged<bool> onDown;

  final VoidCallback? onTap;
  final Widget child;

  @override
  State<_LampPress> createState() => _LampPressState();
}

class _LampPressState extends State<_LampPress> with WidgetsBindingObserver {
  int? pointer;
  FlutterView? view;
  late Size size;
  late double scale;
  bool interrupted = false;

  void begin(PointerDownEvent event) {
    if (pointer != null) return;
    pointer = event.pointer;
    widget.onDown(true);
    final target = View.of(context);
    view = target;
    size = target.physicalSize;
    scale = target.devicePixelRatio;
    interrupted = false;
    WidgetsBinding.instance.addObserver(this);
    HardwareKeyboard.instance.addHandler(handleKey);
  }

  bool handleKey(KeyEvent event) {
    if (pointer == null ||
        event is! KeyDownEvent ||
        event.logicalKey != LogicalKeyboardKey.escape) {
      return false;
    }
    // Keyboard events are shared across views. Respect a sibling's focus.
    final focus = FocusManager.instance.primaryFocus?.context;
    final owner = focus != null && focus.mounted ? View.maybeOf(focus) : null;
    if (owner == view ||
        (owner == null &&
            WidgetsBinding.instance.platformDispatcher.views.length == 1)) {
      interrupted = true;
    }
    return false;
  }

  void finish(PointerEvent event) {
    if (event.pointer == pointer) { stop(); widget.onDown(false); }
  }

  void stop() {
    if (pointer == null) return;
    HardwareKeyboard.instance.removeHandler(handleKey);
    WidgetsBinding.instance.removeObserver(this);
    pointer = null;
    view = null;
  }

  @override
  void didChangeViewFocus(ViewFocusEvent event) {
    if (event.viewId == view?.viewId &&
        event.state == ViewFocusState.unfocused) {
      interrupted = true;
    }
  }

  // Metrics are dispatched to every view. A sibling resizing must not
  // consume this view's click. Latch the first change even if it reverses
  // before layout runs. No observer remains when the pointer is released.
  @override
  void didChangeMetrics() {
    final target = view;
    if (target != null &&
        (target.physicalSize != size || target.devicePixelRatio != scale)) {
      interrupted = true;
    }
  }

  @override
  void didChangePlatformBrightness() {
    interrupted = true;
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state != AppLifecycleState.resumed) interrupted = true;
  }

  @override
  void dispose() {
    stop();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final action = widget.onTap;
    return Listener(
      onPointerDown: action == null ? null : begin,
      onPointerUp: finish,
      onPointerCancel: finish,
      child: GestureDetector(
        behavior: HitTestBehavior.opaque,
        onTap: action == null
            ? null
            : () {
                if (!interrupted) action();
              },
        child: widget.child,
      ),
    );
  }
}

/// A snapshot from one window's own command dispatcher. Publish a new snapshot
/// on any role, target or style change. Publish null to return the painted strip.
class PaintedCaptionActions {
  const PaintedCaptionActions({
    required this.viewId,
    required this.close,
    this.minimize,
    this.zoom,
    this.maximized = false,
  });
  final int viewId;
  final VoidCallback close;
  final VoidCallback? minimize, zoom;
  final bool maximized;
}

/// An existing full-width custom Row with one keyed child per window
/// command. The host owns the drag area, shortcuts and all business widgets.
/// Supply a fresh action snapshot on a command, target or skin change.
class InlineCaptionRow extends StatelessWidget {
  const InlineCaptionRow({
    super.key,
    required this.original,
    required this.actions,
    required this.closeKey,
    this.controlGroupKey,
    this.minimizeKey,
    this.zoomKey,
    this.lights = true,
  });

  final Row original;
  final PaintedCaptionActions actions;

  /// Scope keys to a direct child Row, optionally wrapped in plain Padding.
  /// Other controls in that group remain in their original layout.
  final Key? controlGroupKey;
  final Key closeKey;
  final Key? minimizeKey, zoomKey;
  final bool lights;

  @override
  Widget build(BuildContext context) {
    final row = original;
    if (row.runtimeType != Row) return row;
    final keys = [
      closeKey,
      if (minimizeKey != null) minimizeKey!,
      if (zoomKey != null) zoomKey!,
    ];
    final controls = keys.toSet();
    final spec = actions;
    final groupKey = controlGroupKey;
    Row? group;
    Padding? inset;
    if (groupKey != null) {
      for (final child in row.children) {
        final pad = child is Padding && child.runtimeType == Padding
            ? child
            : null;
        final candidate = pad?.child ?? child;
        if (candidate.key != groupKey) continue;
        if (group != null ||
            candidate is! Row ||
            candidate.runtimeType != Row) {
          return row;
        }
        group = candidate;
        inset = pad;
      }
      if (group == null) return row;
    }
    final source = group ?? row;
    var invalidControl = false;
    final found = <Key>{};
    for (final child in source.children) {
      final key = child.key;
      if (key != null && controls.contains(key)) {
        if (child is Flexible || child is Spacer || !found.add(key)) {
          invalidControl = true;
          break;
        }
      }
    }
    final valid =
        spec.viewId == View.of(context).viewId &&
        (spec.minimize != null) == (minimizeKey != null) &&
        (spec.zoom != null) == (zoomKey != null) &&
        controls.length == keys.length &&
        !invalidControl &&
        found.length == controls.length;
    final onlyControls = source.children.length == controls.length;
    final onlyLamps =
        onlyControls && (group == null || row.children.length == 1);
    final businessCount = group == null
        ? row.children.length - controls.length
        : row.children.length - (onlyControls ? 1 : 0);
    final direction = row.textDirection ?? Directionality.of(context);
    final layout = (
      direction,
      groupKey,
      inset?.key,
      inset?.padding,
      row.spacing,
      source.textDirection,
      row.crossAxisAlignment,
    );
    return LayoutBuilder(
      builder: (context, box) {
        final requiredWidth = controls.length * 20 + row.spacing * businessCount;
        // Preserve complete hit targets on very narrow control-only rows.
        final leading = (box.maxWidth - requiredWidth).clamp(0.0, 8.0).toDouble();
        final enabled =
            lights &&
            valid &&
            box.hasTightWidth &&
            box.hasBoundedWidth &&
            box.minHeight > 0 &&
            box.maxWidth >= requiredWidth;
        final lamps = <Widget>[
          if (enabled) ...[
            SizedBox(width: leading),
            _Lamp('Close', _LampSlot.close, spec.close, (
              spec,
              layout,
              closeKey,
            )),
            if (spec.minimize != null)
              _Lamp('Minimize', _LampSlot.minimize, spec.minimize, (
                spec,
                layout,
                minimizeKey,
              )),
            if (spec.zoom != null)
              _Lamp(
                spec.maximized ? 'Restore' : 'Maximize',
                _LampSlot.zoom,
                spec.zoom,
                (spec, layout, zoomKey),
              ),
          ],
        ];
        // A control-only title (e.g. a close-only child) needs neither a
        // business slot nor a trailing spacing interval.
        if (valid && onlyLamps) {
          if (!enabled) return row;
          return Row(
            key: row.key,
            textDirection: TextDirection.ltr,
            children: lamps,
          );
        }
        // Stable keys keep unkeyed business children mounted when the
        // controls change ends. Keep the original Row direction and ordering.
        final members = _members(source, controls, enabled);
        final content = group == null
            ? members
            : <Widget>[
                for (final child in row.children)
                  if (!identical(child, inset ?? group))
                    child
                  else if (members.isNotEmpty)
                    if (inset != null)
                      Padding(
                        key: inset.key,
                        padding: inset.padding,
                        child: _withChildren(group, members),
                      )
                    else
                      _withChildren(group, members),
              ];
        // The original row distributes only business widgets. Its alignment
        // cannot center the lights or insert space between their commands.
        // Keep the same subtree when yielding controls back to the host.
        return Flex(
          direction: Axis.horizontal,
          textDirection: TextDirection.ltr,
          mainAxisSize: MainAxisSize.min,
          spacing: row.spacing,
          children: [
            if (enabled)
              Row(
                mainAxisSize: MainAxisSize.min,
                textDirection: TextDirection.ltr,
                children: lamps,
              ),
            Flexible(
              fit: box.hasTightWidth && box.hasBoundedWidth
                  ? FlexFit.tight
                  : FlexFit.loose,
              child: ConstrainedBox(
                constraints: BoxConstraints(minHeight: box.minHeight),
                child: _withChildren(row, content),
              ),
            ),
          ],
        );
      },
    );
  }

  static List<Widget> _members(Row source, Set<Key> controls, bool enabled) {
    final content = <Widget>[];
    var index = 0;
    for (final child in source.children) {
      if (controls.contains(child.key)) {
        if (!enabled) content.add(child);
      } else {
        content.add(
          child.key == null
              ? KeyedSubtree(key: _CaptionContentKey(index), child: child)
              : child,
        );
        index++;
      }
    }
    return content;
  }

  static Row _withChildren(Row row, List<Widget> children) => Row(
    key: row.key,
    mainAxisSize: row.mainAxisSize,
    mainAxisAlignment: row.mainAxisAlignment,
    crossAxisAlignment: row.crossAxisAlignment,
    spacing: row.spacing,
    textDirection: row.textDirection,
    verticalDirection: row.verticalDirection,
    textBaseline: row.textBaseline,
    children: children,
  );
}

class _CaptionContentKey extends ValueKey<int> {
  const _CaptionContentKey(super.value);
}

/// Opt in only for a frameless window's full-width, exclusively painted
/// caption. Keep the surrounding height, decoration and body in the host.
/// The host supplies the drag area and any non-window actions in [content].
/// If the canvas already contains the drag area and business actions, pass
/// the very same globally keyed child as [content] so its state survives
/// handoff. A row with individual window controls belongs to the inline API.
class PaintedCaptionFallback extends StatefulWidget {
  const PaintedCaptionFallback({
    super.key,
    required this.original,
    required this.content,
    required this.actions,
  });

  final GestureDetector original;
  final Widget content;
  final ValueListenable<PaintedCaptionActions?> actions;

  @override
  State<PaintedCaptionFallback> createState() => _PaintedCaptionState();
}

class _PaintedCaptionState extends State<PaintedCaptionFallback> {
  int revision = 0;

  void changed() => setState(() => revision++);

  @override
  void initState() {
    super.initState();
    widget.actions.addListener(changed);
  }

  @override
  void didUpdateWidget(PaintedCaptionFallback oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.original.key != widget.original.key ||
        oldWidget.content.key != widget.content.key) {
      revision++;
    }
    if (!identical(oldWidget.actions, widget.actions)) {
      oldWidget.actions.removeListener(changed);
      revision++;
      widget.actions.addListener(changed);
    }
  }

  @override
  void dispose() {
    widget.actions.removeListener(changed);
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final spec = widget.actions.value;
    final canvas = widget.original.child;
    if (spec == null ||
        spec.viewId != View.of(context).viewId ||
        canvas is! CustomPaint ||
        (canvas.child != null &&
            (!identical(canvas.child, widget.content) ||
                widget.content.key is! GlobalKey ||
                widget.content is ParentDataWidget)) ||
        (canvas.painter == null && canvas.foregroundPainter == null)) {
      return widget.original;
    }
    final epoch = revision;
    final direction = Directionality.of(context);
    Widget light(String label, _LampSlot slot, VoidCallback command) {
      return _Lamp(label, slot, () {
        // A press can outlive multiple changes before the next frame.
        if (mounted &&
            revision == epoch &&
            identical(widget.actions.value, spec)) {
          command();
        }
      }, (this, epoch, direction, label));
    }

    // The old painting, recognizers and accessibility actions leave together.
    // Keep the content subtree stable when a window capability changes.
    return LayoutBuilder(
      builder: (context, box) {
        final count =
            1 + (spec.minimize == null ? 0 : 1) + (spec.zoom == null ? 0 : 1);
        if (!box.isTight ||
            !box.hasBoundedWidth ||
            !box.hasBoundedHeight ||
            box.maxWidth <= count * 20 ||
            box.maxHeight <= 0) {
          return widget.original;
        }
        return Row(
          textDirection: TextDirection.ltr,
          children: [
            // A narrow row must retain room for content and drag gestures.
            SizedBox(width: ((box.maxWidth - count * 20) / 2).clamp(0.0, 8.0).toDouble()),
            light('Close', _LampSlot.close, spec.close),
            if (spec.minimize != null)
              light('Minimize', _LampSlot.minimize, spec.minimize!),
            if (spec.zoom != null)
              light(
                spec.maximized ? 'Restore' : 'Maximize',
                _LampSlot.zoom,
                spec.zoom!,
              ),
            Expanded(
              key: const ValueKey(_PaintedCaptionState),
              child: widget.content,
            ),
          ],
        );
      },
    );
  }
}
