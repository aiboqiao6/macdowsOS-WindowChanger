// Real, independent FlutterViews on one Windows engine. All test input is
// dispatched by view ID. Measurements never enter the caption implementation.
import 'dart:async';
import 'dart:io';
import 'dart:ui' as ui;

import 'package:flutter/gestures.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:window_manager/window_manager.dart';

import 'inline_window_caption.dart';

const bridge = BasicMessageChannel<String>('fixture.windows', StringCodec());
final logFile = File('layout.log');
final binding = WidgetsFlutterBinding.ensureInitialized();
int pointer = 0;
void note(String message) =>
    logFile.writeAsStringSync('$message\n', mode: FileMode.append, flush: true);
void check(bool valid, String what) {
  note('${valid ? "PASS" : "FAIL"} $what');
  if (!valid) throw StateError(what);
}

Future<void> frame() => binding.endOfFrame.timeout(const Duration(seconds: 4));
Future<void> send(String op) async {
  final result = await bridge.send(op).timeout(const Duration(seconds: 4));
  check(result == 'ok', 'native $op $result');
}

Iterable<Element> descendants(BuildContext node) sync* {
  final children = <Element>[];
  node.visitChildElements(children.add);
  for (final element in children) {
    yield element;
    yield* descendants(element);
  }
}

Rect bounds(BuildContext item) {
  final box = item.findRenderObject()! as RenderBox;
  return box.localToGlobal(Offset.zero) & box.size;
}

const customRow = bool.fromEnvironment('CUSTOM_ROW');
const closeKey = ValueKey('original-close');
const minKey = ValueKey('original-min');
const zoomKey = ValueKey('original-zoom');

class Host {
  Host(this.view) {
    commands = ValueNotifier(actions());
  }
  final ui.FlutterView view;
  final title = GlobalKey();
  final help = GlobalKey();
  late final ValueNotifier<ViewCaptionActions> commands;
  bool mirrored = false, enabled = true;
  int helps = 0, calls = 0;
  final helped = Completer<void>();
  Future<void> tapHelp() async {
    press(help.currentContext!)();
    await helped.future.timeout(const Duration(seconds: 2));
  }

  Completer<String>? waiting;
  int get id => view.viewId;
  void invoke(String name) {
    ++calls;
    final next = waiting;
    waiting = null;
    if (next == null) throw StateError('unexpected $id/$name');
    next.complete(name);
  }

  ViewCaptionActions actions({bool zoomed = false, bool single = false}) =>
      ViewCaptionActions(
        viewId: id,
        close: () => invoke('close'),
        startDragging: () => invoke('drag'),
        minimize: single ? null : () => invoke('min'),
        zoom: single ? null : () => invoke(zoomed ? 'restore' : 'zoom'),
        maximized: zoomed,
      );
  Widget customTitle() => ValueListenableBuilder<ViewCaptionActions>(
    valueListenable: commands,
    builder: (_, spec, _) {
      Widget button(Key key, VoidCallback action) => GestureDetector(
        key: key,
        onTap: action,
        child: const SizedBox(width: 36, height: 32),
      );
      final onlyClose = spec.minimize == null && spec.zoom == null;
      final grouped = view != view.platformDispatcher.implicitView;
      const group = ValueKey('window-commands');
      final buttons = <Widget>[
        if (spec.minimize != null) button(minKey, spec.minimize!),
        if (!onlyClose)
          TextButton(
            key: help,
            onPressed: () {
              if (++helps == 1) helped.complete();
            },
            child: const Text('Inspect'),
          ),
        if (spec.zoom != null) button(zoomKey, spec.zoom!),
        button(closeKey, spec.close),
      ];
      final drag = GestureDetector(
        behavior: HitTestBehavior.opaque,
        onPanStart: (_) => spec.startDragging(),
        child: const Text('Drag'),
      );
      return SizedBox.expand(
        child: InlineCaptionRow(
          key: title,
          lights: enabled,
          actions: spec,
          closeKey: closeKey,
          controlGroupKey: grouped ? group : null,
          minimizeKey: spec.minimize == null ? null : minKey,
          zoomKey: spec.zoom == null ? null : zoomKey,
          original: Row(
            mainAxisAlignment: mirrored
                ? MainAxisAlignment.center
                : MainAxisAlignment.spaceBetween,
            children: [
              if (!onlyClose) mirrored ? drag : Flexible(child: drag),
              if (grouped)
                Row(
                  key: group,
                  mainAxisSize: MainAxisSize.min,
                  spacing: 4,
                  children: buttons,
                )
              else
                ...buttons,
            ],
          ),
        ),
      );
    },
  );

  Widget build() => View(
    key: ValueKey(id),
    view: view,
    child: MaterialApp(
      home: Directionality(
        textDirection: mirrored ? TextDirection.rtl : TextDirection.ltr,
        child: Scaffold(
          appBar: PreferredSize(
            preferredSize: const Size.fromHeight(48),
            child: customRow
                ? customTitle()
                : InlineWindowCaption(
                    key: title,
                    lights: enabled,
                    viewActions: commands,
                    title: TextButton(
                      key: help,
                      onPressed: () {
                        if (++helps == 1) helped.complete();
                      },
                      child: const Text('Inspect'),
                    ),
                  ),
          ),
          body: Center(child: Text('View $id')),
        ),
      ),
    ),
  );
  Iterable<Element> get nodes => descendants(title.currentContext!);
  Iterable<Element> lamps(String label) => nodes.where((element) {
    final widget = element.widget;
    return widget is Semantics && widget.properties.label == label;
  });
  Element lamp(String label) => lamps(label).single;
  int get old => nodes
      .where(
        (e) => customRow
            ? const [closeKey, minKey, zoomKey].contains(e.widget.key)
            : e.widget is WindowCaptionButton,
      )
      .length;
  void layout(String stage, {bool zoomed = false, bool single = false}) {
    final header = bounds(title.currentContext!);
    final red = bounds(lamp('Close'));
    check(
      View.of(title.currentContext!).viewId == id &&
          header.left == 0 &&
          red.left == header.left &&
          old == 0 &&
          red.width > 0 &&
          red.height > 0 &&
          (!customRow ||
              single ||
              (bounds(lamp('Minimize')).left == red.right &&
                  bounds(lamp(zoomed ? 'Restore' : 'Maximize')).left ==
                      bounds(lamp('Minimize')).right)) &&
          (customRow && single
              ? help.currentContext == null
              : bounds(help.currentContext!).left >= red.right) &&
          (single
              ? lamps('Minimize').isEmpty &&
                    lamps('Maximize').isEmpty &&
                    lamps('Restore').isEmpty
              : bounds(lamp('Minimize')).left >= red.right &&
                    bounds(lamp(zoomed ? 'Restore' : 'Maximize')).left >=
                        bounds(lamp('Minimize')).right),
      'view=$id $stage left=${red.left} old=$old custom=$customRow '
      'grouped=${customRow && view != view.platformDispatcher.implicitView} '
      'layout=${!customRow
          ? 'stock'
          : single
          ? 'close-only'
          : mirrored
          ? 'fixed'
          : 'distributed'}',
    );
  }

  VoidCallback press(BuildContext element) {
    final center = bounds(element).center;
    final p = ++pointer;
    GestureBinding.instance.handlePointerEvent(
      PointerDownEvent(viewId: id, pointer: p, position: center),
    );
    return () => GestureBinding.instance.handlePointerEvent(
      PointerUpEvent(viewId: id, pointer: p, position: center),
    );
  }

  Future<void> command(String label, String action) async {
    final result = waiting = Completer<String>();
    press(lamp(label))();
    check(
      await result.future.timeout(const Duration(seconds: 2)) == action,
      'view=$id $label dispatch',
    );
    await send('$id/$action');
  }
}

Future<void> exercise() async {
  final ids = (await bridge.send('ids'))!.split(',').map(int.parse).toList();
  await windowManager.ensureInitialized();
  final dispatcher = binding.platformDispatcher;
  final owner = Host(dispatcher.view(id: ids.first)!);
  final child = Host(dispatcher.view(id: ids.last)!);
  check(
    dispatcher.views.length == 2 &&
        owner.id != child.id &&
        owner.view == dispatcher.implicitView,
    'two platform views',
  );
  Future<void> render({bool both = true}) async {
    runWidget(ViewCollection(views: [owner.build(), if (both) child.build()]));
    await frame();
  }

  child.mirrored = true;
  await render();
  owner.layout('first');
  child.layout('first RTL');
  await send('present');
  await frame();
  await child.tapHelp();
  check(child.helps == 1 && owner.helps == 0, 'only child help');
  final stale = child.press(child.lamp('Close'));
  child.commands.value = child.actions(single: true);
  await frame();
  stale();
  child.layout('single', single: true);
  check(
    child.calls == 0 && owner.calls == 0,
    'old close cancelled on role change',
  );
  child.commands.value = child.actions();
  await frame();
  await child.command('Maximize', 'zoom');
  child.commands.value = child.actions(zoomed: true);
  child.mirrored = false;
  await render();
  child.layout('zoomed', zoomed: true);
  owner.layout('unaffected');
  await child.command('Restore', 'restore');
  child.commands.value = child.actions();
  await frame();
  child.layout('restored');
  child.enabled = false;
  await render();
  check(
    child.old == 3 && child.lamps('Close').isEmpty && owner.old == 0,
    'withdraw only child',
  );
  child.enabled = true;
  await render();
  await child.command('Close', 'close');
  child.layout('veto');
  check(child.calls == 3 && owner.calls == 0, 'commands stayed on child');
  await render(both: false);
  check(child.title.currentContext == null, 'child widget unmounted');
  child.commands.dispose();
  await send('release');
  await frame();
  check(
    dispatcher.view(id: child.id) == null && dispatcher.views.length == 1,
    'secondary view removed',
  );
  owner.layout('after child');
  await owner.tapHelp();
  check(owner.helps == 1 && child.helps == 1, 'owner help remains active');
  await owner.command('Close', 'close');
  check(owner.calls == 1, 'one owner close veto');
  note('PASS single engine');
  await bridge.send('finish');
}

Future<void> main() async {
  final _ = binding;
  FlutterError.onError = (details) {
    note('ERROR ${details.exceptionAsString()}');
  };
  try {
    await exercise();
  } catch (error, stack) {
    note('FAIL $error\n$stack');
    await bridge.send('failed');
  }
}
