import 'dart:async';

import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:title_layout_fixture/inline_window_caption.dart';
import 'package:window_manager/window_manager.dart';

void main() {
  testWidgets('whole title replacement and events while no title is mounted', (
    tester,
  ) async {
    const channel = MethodChannel('window_manager');
    final messenger = tester.binding.defaultBinaryMessenger;
    final queries = <Completer<bool>>[];
    final commands = <String>[];
    final listeners = windowManager.listeners.length;
    messenger.setMockMethodCallHandler(channel, (call) async {
      if (call.method == 'isMaximized') {
        final query = Completer<bool>();
        queries.add(query);
        return query.future;
      }
      commands.add(call.method);
      return null;
    });
    addTearDown(() => messenger.setMockMethodCallHandler(channel, null));
    Future<void> notify(String name) => messenger.handlePlatformMessage(
      channel.name,
      channel.codec.encodeMethodCall(
        MethodCall('onEvent', {'eventName': name}),
      ),
      (_) {},
    );
    final opening = InlineCaptionSession.open();
    await notify('maximize');
    queries.single.complete(false);
    final session = await opening;
    Widget host(int id, {bool lights = true}) => Directionality(
      textDirection: TextDirection.rtl,
      child: InlineWindowCaption(
        key: ValueKey(id),
        session: session,
        lights: lights,
      ),
    );
    Finder button(String role) => find.byWidgetPredicate(
      (w) => w is Semantics && w.properties.label == role,
    );
    await tester.pumpWidget(host(1));
    expect(button('Restore'), findsOneWidget);
    expect(windowManager.listeners, hasLength(listeners + 2));
    await tester.pumpWidget(host(2));
    expect(button('Restore'), findsOneWidget);
    expect(
      tester.getRect(button('Close')).left,
      tester.getRect(find.byType(InlineWindowCaption)).left + 8,
    );
    expect(find.byType(WindowCaptionButton), findsNothing);
    queries[1].complete(false);
    await tester.pump();
    expect(button('Restore'), findsOneWidget);
    await tester.tap(button('Restore'));
    await tester.pump();
    expect(commands, ['unmaximize']);
    await tester.pumpWidget(const SizedBox());
    expect(windowManager.listeners, hasLength(listeners + 1));
    await notify('unmaximize');
    queries[2].complete(true);
    await tester.pumpWidget(host(3));
    expect(button('Maximize'), findsOneWidget);
    await notify('maximize');
    queries[3].complete(false);
    await tester.pump();
    expect(button('Restore'), findsOneWidget);
    await tester.pumpWidget(host(4, lights: false));
    expect(find.byType(WindowCaptionButton), findsNWidgets(3));
    expect(
      tester
          .widgetList<WindowCaptionButton>(find.byType(WindowCaptionButton))
          .any((b) => b.iconName?.contains('unmaximize') == true),
      isTrue,
    );
    await tester.pumpWidget(const SizedBox());
    final count = queries.length;
    await tester.pump(const Duration(seconds: 3));
    expect(queries, hasLength(count));
    session.dispose();
    session.dispose();
    expect(windowManager.listeners, hasLength(listeners));
    expect(tester.takeException(), isNull);
  });
}
