// A standalone host for the stock plugin. Only the test measures child bounds
// and dispatches input. Pointer events stay inside this Flutter view.
import 'dart:async';
import 'dart:io';

import 'package:flutter/gestures.dart';
// Use the SDK Material classes used by the pinned window_manager hosts.
// ignore: deprecated_member_use
import 'package:flutter/material.dart';
import 'package:window_manager/window_manager.dart';

import 'inline_window_caption.dart';

late final File logFile;
late final String role;
InlineCaptionSession? session;
void record(String line) =>
    logFile.writeAsStringSync('$line\n', mode: FileMode.append, flush: true);
void check(bool ok, String label) {
  record('$label=$ok');
  if (!ok) throw StateError(label);
}

Future<void> main(List<String> args) async {
  role = args.isEmpty ? 'native' : args.single;
  logFile = File('flutter-$role.log');
  WidgetsFlutterBinding.ensureInitialized();
  await windowManager.ensureInitialized();
  // This fixture, like any existing self-drawn host, owns its frame policy.
  await windowManager.waitUntilReadyToShow(
    const WindowOptions(
      titleBarStyle: TitleBarStyle.hidden,
      windowButtonVisibility: false,
    ),
  );
  await windowManager.setPreventClose(true);
  if (role != 'native') session = await InlineCaptionSession.open();
  runApp(const MaterialApp(home: Host()));
}

// This fixture's stock drawing is a single close surface without a widget row.
class _PaintedClose extends CustomPainter {
  @override
  void paint(Canvas canvas, Size size) {
    canvas.drawColor(const Color(0xff464646), BlendMode.src);
    final text = TextPainter(
      text: const TextSpan(
        text: 'Close',
        style: TextStyle(color: Colors.white),
      ),
      textDirection: TextDirection.ltr,
      textAlign: TextAlign.center,
    )..layout(minWidth: size.width, maxWidth: size.width);
    text.paint(canvas, Offset.zero);
    text.dispose();
  }

  @override
  bool shouldRepaint(_PaintedClose oldDelegate) => false;
}

class Host extends StatefulWidget {
  const Host({super.key});
  @override
  State<Host> createState() => _HostState();
}

class _HostState extends State<Host> with WindowListener {
  final painted =
      const bool.fromEnvironment('PAINTED_CHILD') && role == 'child';
  final commands = ValueNotifier<PaintedCaptionActions?>(null);
  final scoped = const bool.fromEnvironment('VIEW_CHILD') && role == 'child';
  // This fixture gives the child its own engine and therefore its own
  // native dispatcher. A shared engine must bind callbacks by view ID.
  ViewCaptionActions scopedActions(bool zoomed) => ViewCaptionActions(
    viewId: WidgetsBinding.instance.platformDispatcher.implicitView!.viewId,
    close: () {
      record('view-close');
      windowManager.close();
    },
    startDragging: windowManager.startDragging,
    minimize: windowManager.minimize,
    maximized: zoomed,
    zoom: zoomed ? windowManager.unmaximize : () => windowManager.maximize(),
  );
  late final viewCommands = ValueNotifier(scopedActions(false));
  final stockSurface = GlobalKey();
  void publish(bool zoomed) {
    commands.value = PaintedCaptionActions(
      viewId: WidgetsBinding.instance.platformDispatcher.implicitView!.viewId,
      close: windowManager.close,
      minimize: windowManager.minimize,
      maximized: zoomed,
      zoom: zoomed ? windowManager.unmaximize : () => windowManager.maximize(),
    );
  }

  var caption = GlobalKey();
  final help = GlobalKey();
  int pointer = 0, clicks = 0, vetoes = 0;
  final helped = Completer<void>();
  final shown = Completer<void>();
  bool active = true, mirrored = false;
  String? expected;
  Completer<void>? event;
  @override
  void initState() {
    super.initState();
    if (painted) publish(false);
    windowManager.addListener(this);
    WidgetsBinding.instance.addPostFrameCallback((_) => exercise());
  }

  @override
  void dispose() {
    commands.dispose();
    if (scoped) viewCommands.dispose();
    windowManager.removeListener(this);
    session?.dispose();
    super.dispose();
  }

  @override
  void onWindowEvent(String name) {
    if (scoped && (name == 'maximize' || name == 'unmaximize')) {
      viewCommands.value = scopedActions(name == 'maximize');
    }
    if (painted && active && (name == 'maximize' || name == 'unmaximize')) {
      publish(name == 'maximize');
    }
    if (name == 'show' && !shown.isCompleted) shown.complete();
    if (name == 'close') vetoes++;
    if (expected == name && event != null && !event!.isCompleted) {
      record('event=$name');
      event!.complete();
    }
  }

  Iterable<Element> nodes(BuildContext context) sync* {
    final children = <Element>[];
    context.visitChildElements(children.add);
    for (final child in children) {
      yield child;
      yield* nodes(child);
    }
  }

  Iterable<Element> get parts => nodes(caption.currentContext!);
  Element button(String label) => parts.singleWhere((e) {
    final item = e.widget;
    return item is Semantics && item.properties.label == label;
  });
  Rect bounds(BuildContext item) {
    final box = item.findRenderObject()! as RenderBox;
    return box.localToGlobal(Offset.zero) & box.size;
  }

  void tap(BuildContext button) {
    final at = bounds(button).center;
    final id = ++pointer;
    GestureBinding.instance.handlePointerEvent(
      PointerDownEvent(pointer: id, position: at),
    );
    GestureBinding.instance.handlePointerEvent(
      PointerUpEvent(pointer: id, position: at),
    );
  }

  Future<void> action(String name, void Function() invoke) async {
    expected = name;
    event = Completer<void>();
    invoke();
    await event!.future.timeout(const Duration(seconds: 4));
    expected = null;
    if (name == 'maximize' || name == 'unmaximize') {
      await WidgetsBinding.instance.endOfFrame.timeout(
        const Duration(seconds: 4),
      );
    } else {
      await Future<void>.delayed(const Duration(milliseconds: 180));
    }
  }

  Size? originalBand;
  void layout(String name, String green) {
    final frame = bounds(caption.currentContext!);
    originalBand ??= frame.size;
    if (painted)
      check(frame.height == originalBand!.height, 'same-title-height');
    final close = bounds(button('Close'));
    final minimize = bounds(button('Minimize'));
    final maximize = bounds(button(green));
    final drag = bounds(
      parts.singleWhere(
        (e) => scoped
            ? e.widget is GestureDetector &&
                  (e.widget as GestureDetector).onPanStart != null
            : e.widget is DragToMoveArea,
      ),
    );
    check(
      close.left == frame.left &&
          close.right <= minimize.left &&
          minimize.right <= maximize.left &&
          maximize.right <= drag.left &&
          stockSurface.currentContext == null &&
          !parts.any((e) => e.widget is WindowCaptionButton),
      name,
    );
  }

  Future<void> exerciseOwned() async {
    if (role == 'owner') {
      // The native test runner posts a single close request to this window
      // only after the owned window has finished destruction.
      expected = 'close';
      event = Completer<void>();
      await windowManager.setTitle('owner-ready');
      await event!.future.timeout(const Duration(seconds: 12));
      check(
        vetoes == 1 &&
            !await windowManager.isMaximized() &&
            await windowManager.isVisible(),
        'owner-state',
      );
      layout('owner-after-child', 'Maximize');
      tap(help.currentContext!);
      await helped.future.timeout(const Duration(seconds: 2));
      check(clicks == 1, 'owner-help');
    } else {
      await action('close', () => tap(button('Close')));
      check(vetoes == 1 && await windowManager.isVisible(), 'owned-close-veto');
      // The OS changes the action between pointer down and up.
      final green = bounds(button('Maximize')).center;
      final held = ++pointer;
      GestureBinding.instance.handlePointerEvent(
        PointerDownEvent(pointer: held, position: green),
      );
      await action('maximize', () => unawaited(windowManager.maximize()));
      layout('owned-changed-before-release', 'Restore');
      GestureBinding.instance.handlePointerEvent(
        PointerUpEvent(pointer: held, position: green),
      );
      await WidgetsBinding.instance.endOfFrame;
      check(await windowManager.isMaximized(), 'owned-no-reverse-on-release');
      final retiredClose =
          (button('Close').widget as Semantics).properties.onTap!;
      setState(() {
        caption = GlobalKey();
        mirrored = true;
      });
      await WidgetsBinding.instance.endOfFrame;
      layout('owned-replacement-first-frame', 'Restore');
      retiredClose();
      await action('unmaximize', () => tap(button('Restore')));
      check(!await windowManager.isMaximized(), 'owned-restored');
      layout('owned-restored-first-frame', 'Maximize');
      check(vetoes == 1, 'owned-replaced-close-inert');
      final oldClose = (button('Close').widget as Semantics).properties.onTap!;
      if (painted) commands.value = null;
      setState(() {
        caption = GlobalKey();
        active = false;
      });
      await WidgetsBinding.instance.endOfFrame;
      check(
        painted
            ? stockSurface.currentContext != null &&
                  !parts.any((e) => e.widget is DragToMoveArea)
            : parts.where((e) => e.widget is WindowCaptionButton).length == 3,
        painted ? 'owned-painted-restored' : 'owned-originals',
      );
      if (painted) {
        final area = bounds(stockSurface.currentContext!);
        check(
          !area.isEmpty && area.height == originalBand!.height,
          'stock-surface-restored',
        );
      }
      oldClose();
      await action(
        'close',
        () => tap(
          painted
              ? stockSurface.currentContext!
              : parts.lastWhere((e) => e.widget is WindowCaptionButton),
        ),
      );
      check(vetoes == 2, 'owned-stock-close-once');
    }
    record('PASS $role caption');
  }

  Future<void> exercise() async {
    try {
      layout('first-frame', 'Maximize');
      if (role != 'native') {
        // Let the Windows runner show each HWND after the first rasterized
        // frame. An earlier show races its SW_SHOWNORMAL callback on resize.
        await shown.future.timeout(const Duration(seconds: 5));
        check(await windowManager.isVisible(), 'runner-shown');
        await exerciseOwned();
        return;
      }
      await windowManager.show();
      await windowManager.focus();
      await Future<void>.delayed(const Duration(milliseconds: 240));
      tap(help.currentContext!);
      await helped.future.timeout(const Duration(seconds: 2));
      check(clicks == 1, 'help');
      await action('close', () => tap(button('Close')));
      check(vetoes == 1 && await windowManager.isVisible(), 'veto');
      await action('maximize', () => tap(button('Maximize')));
      check(await windowManager.isMaximized(), 'maximized');
      layout('maximized-layout', 'Restore');
      setState(() => active = false);
      await WidgetsBinding.instance.endOfFrame;
      check(
        parts.any(
          (e) =>
              e.widget is WindowCaptionButton &&
              (e.widget as WindowCaptionButton).iconName ==
                  (const bool.fromEnvironment('PNG_CAPTION')
                      ? 'images/ic_chrome_unmaximize.png'
                      : 'icon_chrome_unmaximize'),
        ),
        'stock-restore-first-frame',
      );
      setState(() {
        active = true;
        mirrored = true;
      });
      await WidgetsBinding.instance.endOfFrame;
      layout('reenabled-restore-first-frame', 'Restore');
      await action('unmaximize', () => tap(button('Restore')));
      check(!await windowManager.isMaximized(), 'restored');
      layout('restored-first-frame', 'Maximize');
      await action('minimize', () => tap(button('Minimize')));
      check(await windowManager.isMinimized(), 'minimized');
      await windowManager.restore();
      await Future<void>.delayed(const Duration(milliseconds: 240));
      layout('mirrored', 'Maximize');
      setState(() => active = false);
      await WidgetsBinding.instance.endOfFrame;
      check(
        parts.where((e) => e.widget is WindowCaptionButton).length == 3,
        'originals',
      );
      await action(
        'close',
        () => tap(parts.lastWhere((e) => e.widget is WindowCaptionButton)),
      );
      check(vetoes == 2, 'original-close');
      record('PASS native caption');
    } catch (error, stack) {
      record('FAIL $error\n$stack');
    } finally {
      session?.dispose();
      await windowManager.setPreventClose(false);
      await windowManager.close();
    }
  }

  @override
  Widget build(BuildContext context) {
    return Directionality(
      textDirection: mirrored ? TextDirection.rtl : TextDirection.ltr,
      child: Scaffold(
        appBar: PreferredSize(
          preferredSize: const Size.fromHeight(48),
          child: painted
              ? SizedBox.expand(
                  child: PaintedCaptionFallback(
                    key: caption,
                    actions: commands,
                    original: GestureDetector(
                      key: stockSurface,
                      behavior: HitTestBehavior.opaque,
                      onTap: windowManager.close,
                      child: CustomPaint(painter: _PaintedClose()),
                    ),
                    content: const DragToMoveArea(child: Text('Tool')),
                  ),
                )
              : InlineWindowCaption(
                  key: caption,
                  session: scoped ? null : session,
                  viewActions: scoped ? viewCommands : null,
                  lights: active,
                  title: TextButton(
                    key: help,
                    onPressed: () {
                      clicks++;
                      if (!helped.isCompleted) helped.complete();
                    },
                    child: const Text('Help'),
                  ),
                ),
        ),
        body: const Center(child: Text('Flutter caption fixture')),
      ),
    );
  }
}
