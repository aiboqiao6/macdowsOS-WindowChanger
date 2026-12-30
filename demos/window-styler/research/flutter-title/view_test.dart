import 'dart:ui' as ui;

import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:title_layout_fixture/inline_window_caption.dart';
import 'package:window_manager/window_manager.dart';

// Use a second framework view without submitting two scenes to the test engine.
class _AuxiliaryView extends TestFlutterView {
  _AuxiliaryView(TestFlutterView primary)
    : super(
        view: primary,
        platformDispatcher: primary.platformDispatcher,
        display: primary.display,
      );

  @override
  int get viewId => super.viewId + 1;

  @override
  void render(ui.Scene scene, {ui.Size? size}) {}

  @override
  void updateSemantics(ui.SemanticsUpdate update) {}
}

void main() {
  testWidgets('only the implicit view can use window_manager lights', (
    tester,
  ) async {
    const channel = MethodChannel('window_manager');
    final messenger = tester.binding.defaultBinaryMessenger;
    final commands = <String>[];
    final listeners = windowManager.listeners.length;
    messenger.setMockMethodCallHandler(channel, (call) async {
      if (call.method == 'isMaximized') return false;
      commands.add('${call.method}(${call.arguments})');
      return null;
    });
    addTearDown(() => messenger.setMockMethodCallHandler(channel, null));

    final secondary = _AuxiliaryView(tester.view);
    const main = ValueKey('main');
    const auxiliary = ValueKey('auxiliary');
    Widget frame(ui.FlutterView view, Key key, bool rtl) => View(
      key: ValueKey(view.viewId),
      view: view,
      child: Directionality(
        textDirection: rtl ? TextDirection.rtl : TextDirection.ltr,
        child: Align(
          alignment: Alignment.topCenter,
          child: SizedBox(height: 42, child: InlineWindowCaption(key: key)),
        ),
      ),
    );
    Future<void> show(bool rtl, {bool both = true}) => tester.pumpWidget(
      ViewCollection(
        views: [
          frame(tester.view, main, rtl),
          if (both) frame(secondary, auxiliary, !rtl),
        ],
      ),
      wrapWithView: false,
    );
    Finder inside(Key key, Finder target) =>
        find.descendant(of: find.byKey(key), matching: target);
    final close = find.byWidgetPredicate(
      (w) => w is Semantics && w.properties.label == 'Close',
    );
    final primaryClose = inside(main, close);
    final extraClose = inside(auxiliary, close);
    for (final rtl in [false, true]) {
      await show(rtl);
      expect(
        tester.getRect(primaryClose).left,
        tester.getRect(find.byKey(main)).left + 8,
      );
      if (extraClose.evaluate().isNotEmpty) {
        await tester.tap(extraClose);
        await tester.pump();
        fail('Auxiliary light sent $commands on the implicit window channel');
      }
      expect(
        inside(auxiliary, find.byType(WindowCaptionButton)),
        findsNWidgets(3),
      );
      expect(inside(auxiliary, find.byType(DragToMoveArea)), findsOneWidget);
      expect(inside(main, find.byType(WindowCaptionButton)), findsNothing);
      expect(windowManager.listeners, hasLength(listeners + 3));
    }
    expect(commands, isEmpty);
    await show(false, both: false);
    expect(windowManager.listeners, hasLength(listeners + 2));
    await tester.tap(primaryClose);
    await tester.pump();
    expect(commands, ['close(null)']);
    await tester.pumpWidget(const SizedBox());
    expect(windowManager.listeners, hasLength(listeners));
    expect(tester.takeException(), isNull);
  });

  testWidgets(
    'scoped title actions, drag and rollback stay in the child view',
    (tester) async {
      const channel = MethodChannel('window_manager');
      final messenger = tester.binding.defaultBinaryMessenger;
      final listeners = windowManager.listeners.length;
      final events = <String>[];
      var queries = 0;
      messenger.setMockMethodCallHandler(channel, (call) async {
        if (call.method == 'isMaximized') {
          queries++;
          return true; // The primary window is maximized, the child is not.
        }
        events.add('primary:${call.method}');
        return null;
      });
      addTearDown(() => messenger.setMockMethodCallHandler(channel, null));
      final child = _AuxiliaryView(tester.view);
      ViewCaptionActions actions({
        bool maximized = false,
        bool single = false,
        int? id,
      }) => ViewCaptionActions(
        viewId: id ?? child.viewId,
        close: () => events.add('close'),
        minimize: single ? null : () => events.add('minimize'),
        zoom: single
            ? null
            : () => events.add(maximized ? 'restore' : 'maximize'),
        maximized: maximized,
        startDragging: () => events.add('drag'),
      );
      final first = actions();
      final source = ValueNotifier(first);
      final alternate = ValueNotifier(actions(single: true));
      addTearDown(source.dispose);
      addTearDown(alternate.dispose);
      const key = ValueKey('child title');
      const help = ValueKey('help');
      Future<void> mount({
        bool rtl = false,
        bool lights = true,
        bool swap = false,
        bool dark = false,
      }) => tester.pumpWidget(
        ViewCollection(
          views: [
            View(
              view: tester.view,
              child: const Directionality(
                textDirection: TextDirection.ltr,
                child: InlineWindowCaption(),
              ),
            ),
            View(
              view: child,
              child: Directionality(
                textDirection: rtl ? TextDirection.rtl : TextDirection.ltr,
                child: Align(
                  alignment: Alignment.topCenter,
                  child: SizedBox(
                    height: 42,
                    child: InlineWindowCaption(
                      key: key,
                      lights: lights,
                      brightness: dark ? Brightness.dark : Brightness.light,
                      viewActions: swap ? alternate : source,
                      title: GestureDetector(
                        key: help,
                        onTap: () => events.add('help'),
                        child: const Text('Help'),
                      ),
                    ),
                  ),
                ),
              ),
            ),
          ],
        ),
        wrapWithView: false,
      );
      Finder inside(Finder target) =>
          find.descendant(of: find.byKey(key), matching: target);
      Finder lamp(String label) => inside(
        find.byWidgetPredicate(
          (w) => w is Semantics && w.properties.label == label,
        ),
      );
      final stock = inside(find.byType(WindowCaptionButton));
      final drag = inside(
        find.byWidgetPredicate(
          (w) => w is GestureDetector && w.onPanStart != null,
        ),
      );
      await mount();
      expect(
        tester.getRect(lamp('Close')).left,
        tester.getRect(find.byKey(key)).left + 8,
      );
      expect(stock, findsNothing);
      expect(inside(find.byType(DragToMoveArea)), findsNothing);
      final business = tester.element(find.byKey(help));
      await tester.pumpAndSettle();
      expect(lamp('Maximize'), findsOneWidget);
      final shade = await tester.startGesture(
        tester.getCenter(lamp('Close')),
        view: child,
      );
      await mount(dark: true);
      await mount();
      await shade.up();
      await tester.pumpAndSettle();
      expect(events, isEmpty);
      expect(tester.element(find.byKey(help)), same(business));
      final prior = tester.widget<Semantics>(lamp('Close')).properties.onTap!;
      final down = await tester.startGesture(
        tester.getCenter(lamp('Close')),
        view: child,
      );
      source.value = actions(single: true);
      source.value = first;
      prior();
      await tester.pump();
      await down.up();
      await tester.pump();
      expect(events, isEmpty);
      await tester.tap(lamp('Minimize'));
      await tester.tap(lamp('Maximize'));
      await tester.drag(drag, const Offset(64, 0));
      await tester.tap(find.byKey(help));
      await tester.pump(const Duration(milliseconds: 400));
      expect(events, ['minimize', 'maximize', 'drag', 'help']);
      final before = queries;
      source.value = actions(maximized: true);
      await tester.pump();
      await tester.tap(lamp('Restore'));
      await tester.tap(drag);
      await tester.pump(const Duration(milliseconds: 80));
      await tester.tap(drag);
      await tester.pump(const Duration(seconds: 1));
      expect(events.skip(4), ['restore', 'restore']);
      expect(queries, before);
      await mount(rtl: true, swap: true);
      expect(tester.element(find.byKey(help)), same(business));
      expect(
        tester.getRect(lamp('Close')).left,
        tester.getRect(find.byKey(key)).left + 8,
      );
      expect(lamp('Minimize'), findsNothing);
      expect(lamp('Restore'), findsNothing);
      await tester.tap(lamp('Close'));
      final stale = tester.widget<Semantics>(lamp('Close')).properties.onTap!;
      await mount(lights: false, swap: true);
      expect(stock, findsOneWidget);
      expect(tester.element(find.byKey(help)), same(business));
      stale();
      await tester.tap(stock);
      expect(events.skip(6), ['close', 'close']);
      alternate.value = actions(id: tester.view.viewId);
      await tester.pump();
      expect(lamp('Close'), findsNothing);
      expect(stock, findsNWidgets(3));
      await mount(lights: true, swap: true);
      expect(lamp('Close'), findsNothing);
      expect(stock, findsNWidgets(3));
      expect(
        tester
            .widgetList<WindowCaptionButton>(stock)
            .every((w) => w.onPressed == null),
        isTrue,
      );
      expect(drag, findsNothing);
      await tester.tap(stock.last);
      await tester.tap(find.byKey(help));
      expect(tester.element(find.byKey(help)), same(business));
      expect(events.skip(8), ['help']);
      alternate.value = actions(single: true);
      await tester.pump();
      expect(stock, findsNothing);
      await tester.tap(lamp('Close'));
      expect(events.skip(8), ['help', 'close']);
      await tester.pumpWidget(const SizedBox());
      expect(windowManager.listeners, hasLength(listeners));
      expect(tester.takeException(), isNull);
      expect(events.where((s) => s.startsWith('primary:')), isEmpty);
    },
  );
}
