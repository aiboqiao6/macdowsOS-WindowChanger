// Use the SDK Material classes used by the pinned window_manager hosts.
// ignore: deprecated_member_use
import 'package:flutter/material.dart';
import 'package:flutter/gestures.dart' show kDoubleTapTimeout;
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:title_layout_fixture/inline_window_caption.dart';
import 'package:window_manager/window_manager.dart';

void main() {
  testWidgets('stock caption, first frame, commands, direction and rollback', (
    tester,
  ) async {
    const channel = MethodChannel('window_manager');
    final calls = <String>[];
    var maximized = false;
    final messenger = tester.binding.defaultBinaryMessenger;
    messenger.setMockMethodCallHandler(channel, (call) async {
      calls.add(call.method);
      if (call.method == 'isMaximized') return maximized;
      if (call.method == 'isMinimized' || call.method == 'isFullScreen')
        return false;
      return null;
    });
    addTearDown(() => messenger.setMockMethodCallHandler(channel, null));
    final listeners = windowManager.listeners.length;
    var helpCount = 0;
    const editor = ValueKey('editor');
    const caption = ValueKey('full-width');
    const help = ValueKey('help');
    Widget host({bool rtl = false, bool lights = true, bool dark = false}) {
      return MaterialApp(
        theme: dark ? ThemeData.dark() : ThemeData.light(),
        home: Directionality(
          textDirection: rtl ? TextDirection.rtl : TextDirection.ltr,
          child: Scaffold(
            appBar: PreferredSize(
              preferredSize: const Size.fromHeight(48),
              child: InlineWindowCaption(
                key: caption,
                lights: lights,
                brightness: dark ? Brightness.dark : Brightness.light,
                title: Row(
                  children: [
                    const SizedBox(width: 130, child: TextField(key: editor)),
                    TextButton(
                      key: help,
                      onPressed: () => helpCount++,
                      child: const Text('Help'),
                    ),
                  ],
                ),
              ),
            ),
            body: const SizedBox.expand(),
          ),
        ),
      );
    }

    Finder light(String label) => find.byWidgetPredicate(
      (widget) => widget is Semantics && widget.properties.label == label,
    );
    void layout(String green) {
      final close = tester.getRect(light('Close'));
      final minimize = tester.getRect(light('Minimize'));
      final maximize = tester.getRect(light(green));
      final frame = tester.getRect(find.byKey(caption));
      final drag = tester.getRect(find.byType(DragToMoveArea));
      expect(frame.left, 0);
      expect(close.left, frame.left + 8);
      expect(close.right, minimize.left);
      expect(minimize.right, maximize.left);
      for (final entry in {
        'Close': const Color(0xffff5f57),
        'Minimize': const Color(0xffffbd2e),
        green: const Color(0xff28c840),
      }.entries) {
        final lamp = light(entry.key);
        expect(tester.getSize(lamp).width, 20);
        final dot = find.descendant(
          of: lamp,
          matching: find.byType(DecoratedBox),
        );
        final box = tester.widget<DecoratedBox>(dot).decoration as BoxDecoration;
        expect(box.color, entry.value);
        expect(box.shape, BoxShape.circle);
        expect(tester.getSize(dot), const Size.square(12));
        expect(tester.getCenter(dot), tester.getCenter(lamp));
      }
      expect(maximize.right, lessThanOrEqualTo(drag.left));
      expect(
        find.byType(WindowCaptionButton, skipOffstage: false),
        findsNothing,
      );
    }

    await tester.pumpWidget(host());
    layout('Maximize');
    await tester.pumpAndSettle();
    await tester.tap(find.byKey(help));
    // The original DragToMoveArea recognizes double clicks on the title.
    await tester.pump(kDoubleTapTimeout);
    await tester.pumpAndSettle();
    expect(helpCount, 1);
    final dragArea = find.byType(DragToMoveArea);
    await tester.drag(dragArea, const Offset(50, 0));
    await tester.pumpAndSettle();
    expect(calls.where((m) => m == 'startDragging'), hasLength(1));
    calls.clear();
    for (final change in ['theme', 'mirror']) {
      final press = await tester.startGesture(tester.getCenter(light('Close')));
      await tester.pumpWidget(
        host(dark: change == 'theme', rtl: change == 'mirror'),
      );
      await tester.pumpWidget(host());
      await press.up();
      await tester.pumpAndSettle();
      debugPrint(
        '$change close count: ${calls.where((m) => m == 'close').length}',
      );
    }
    expect(calls.where((m) => m == 'close'), isEmpty);
    await tester.enterText(find.byKey(editor), 'retained');
    final edit = tester.state<EditableTextState>(find.byType(EditableText));
    expect(edit.widget.focusNode.hasFocus, isTrue);
    await tester.pumpWidget(host(rtl: true, dark: true));
    layout('Maximize');
    await tester.pumpAndSettle();
    expect(tester.state(find.byType(EditableText)), same(edit));
    expect(edit.widget.controller.text, 'retained');
    expect(edit.widget.focusNode.hasFocus, isTrue);
    calls.clear();
    for (final label in ['Close', 'Minimize', 'Maximize']) {
      await tester.tap(light(label));
      await tester.pump();
    }
    expect(calls.where((m) => !m.startsWith('is')), [
      'close',
      'minimize',
      'maximize',
    ]);
    maximized = true;
    await messenger.handlePlatformMessage(
      channel.name,
      channel.codec.encodeMethodCall(
        const MethodCall('onEvent', {'eventName': 'maximize'}),
      ),
      (_) {},
    );
    await tester.pump();
    layout('Restore');
    await tester.pumpAndSettle();
    final zoom = tester.state(find.byType(FutureBuilder<bool>));
    await tester.pumpWidget(host());
    layout('Restore');
    expect(tester.state(find.byType(FutureBuilder<bool>)), same(zoom));
    final beforeIdle = calls.length;
    await tester.pump(const Duration(seconds: 3));
    expect(calls, hasLength(beforeIdle));
    await tester.pumpWidget(host(lights: false));
    expect(tester.state(find.byType(FutureBuilder<bool>)), same(zoom));
    expect(
      tester
          .widgetList<WindowCaptionButton>(find.byType(WindowCaptionButton))
          .map((w) => w.iconName),
      contains(
        (const bool.fromEnvironment('PNG_CAPTION')
            ? 'images/ic_chrome_unmaximize.png'
            : 'icon_chrome_unmaximize'),
      ),
    );
    await tester.pumpAndSettle();
    expect(find.byType(WindowCaptionButton), findsNWidgets(3));
    expect(light('Close'), findsNothing);
    expect(tester.state(find.byType(EditableText)), same(edit));
    expect(edit.widget.controller.text, 'retained');
    await tester.tap(find.byType(WindowCaptionButton).last);
    await tester.pump();
    expect(calls.where((m) => m == 'close'), hasLength(2));
    await tester.pumpWidget(host(rtl: true));
    layout('Restore');
    expect(tester.state(find.byType(FutureBuilder<bool>)), same(zoom));
    await tester.tap(light('Restore'));
    await tester.pump();
    expect(calls.where((m) => m == 'unmaximize'), hasLength(1));
    maximized = false;
    await messenger.handlePlatformMessage(
      channel.name,
      channel.codec.encodeMethodCall(
        const MethodCall('onEvent', {'eventName': 'unmaximize'}),
      ),
      (_) {},
    );
    await tester.pump();
    layout('Maximize');
    await tester.pumpWidget(const SizedBox());
    expect(windowManager.listeners, hasLength(listeners));
    expect(tester.takeException(), isNull);
  });
}
