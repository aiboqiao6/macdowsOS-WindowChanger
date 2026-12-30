import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:title_layout_fixture/inline_window_caption.dart';
import 'package:window_manager/window_manager.dart';

void main() {
  testWidgets('a press belongs to the original window action', (tester) async {
    const channel = MethodChannel('window_manager');
    final messenger = tester.binding.defaultBinaryMessenger;
    final calls = <String>[];
    final listeners = windowManager.listeners.length;
    var maximized = false;
    messenger.setMockMethodCallHandler(channel, (call) async {
      if (call.method == 'isMaximized') return maximized;
      calls.add(call.method);
      return null;
    });
    addTearDown(() => messenger.setMockMethodCallHandler(channel, null));

    Future<void> notify(bool value) {
      maximized = value;
      return messenger.handlePlatformMessage(
        channel.name,
        channel.codec.encodeMethodCall(
          MethodCall('onEvent', {
            'eventName': value ? 'maximize' : 'unmaximize',
          }),
        ),
        (_) {},
      );
    }

    Widget host({bool enabled = true, int page = 0, bool rtl = false}) =>
        Directionality(
          textDirection: rtl ? TextDirection.rtl : TextDirection.ltr,
          child: InlineWindowCaption(key: ValueKey(page), lights: enabled),
        );
    Finder light(String role) => find.byWidgetPredicate(
      (w) => w is Semantics && w.properties.label == role,
    );
    VoidCallback callback(String role) =>
        tester.widget<Semantics>(light(role)).properties.onTap!;

    await tester.pumpWidget(host());
    await tester.pumpAndSettle();
    Element target(String role) => tester.element(
      find.descendant(of: light(role), matching: find.byType(GestureDetector)),
    );
    final focus = Focus.of(target('Maximize'));
    focus.requestFocus();
    await tester.pump();
    expect(focus.hasFocus, isTrue);
    final heldClose = await tester.startGesture(
      tester.getCenter(light('Close')),
    );
    tester.binding.handleAppLifecycleStateChanged(AppLifecycleState.inactive);
    tester.binding.handleAppLifecycleStateChanged(AppLifecycleState.resumed);
    await heldClose.up();
    await tester.pump();
    expect(calls, isEmpty);
    expect(focus.hasFocus, isTrue);
    final zoom = callback('Maximize');
    final press = await tester.startGesture(
      tester.getCenter(light('Maximize')),
    );
    await notify(true);
    zoom(); // A queued accessibility command before the next frame.
    final pending = calls.toList();
    calls.clear();
    await tester.pumpAndSettle();
    expect(light('Restore'), findsOneWidget);
    await press.up();
    await tester.pump();
    final changed = calls.toList();
    calls.clear();

    expect(Focus.of(target('Restore')), same(focus));
    expect(focus.hasFocus, isTrue);
    Actions.invoke(target('Restore'), const ActivateIntent());
    await tester.pump();
    expect(calls, ['unmaximize']);
    calls.clear();
    await notify(false);
    await tester.pumpAndSettle();
    zoom(); // The same label has returned after two role changes.
    final recycled = calls.toList();
    calls.clear();
    final oldClose = callback('Close');
    await tester.pumpWidget(host(enabled: false));
    expect(find.byType(WindowCaptionButton), findsNWidgets(3));
    oldClose();
    final detached = calls.toList();
    calls.clear();

    await tester.pumpWidget(host(page: 1));
    await tester.pumpAndSettle();
    final retired = callback('Close');
    await tester.pumpWidget(host(page: 2, rtl: true));
    await tester.pumpAndSettle();
    retired();
    final rebuilt = calls.toList();
    calls.clear();
    final continuing = await tester.startGesture(
      tester.getCenter(light('Close')),
    );
    await tester.pumpWidget(host(page: 2));
    await continuing.up();
    await tester.pump();
    // Direction changes retire the recognizer even when physical order
    // stays fixed. A fresh gesture must reach the current window once.
    expect(calls, isEmpty);
    await tester.tap(light('Close'));
    await tester.pump();
    await tester.tap(light('Maximize'));
    await tester.pump();
    final valid = calls.toList();
    await tester.pumpWidget(const SizedBox());
    expect(windowManager.listeners, hasLength(listeners));
    final results = [pending, changed, recycled, detached, rebuilt, valid];
    debugPrint('pending/press/recycled/detached/rebuilt/current: $results');
    expect(results, [
      [],
      [],
      [],
      [],
      [],
      ['close', 'maximize'],
    ]);
    expect(tester.takeException(), isNull);
  });
}
