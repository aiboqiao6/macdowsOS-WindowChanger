import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:title_layout_fixture/inline_window_caption.dart';

class _Strip extends CustomPainter {
  @override
  void paint(Canvas canvas, Size size) {
    canvas.drawColor(const Color(0xff303030), BlendMode.src);
  }

  @override
  bool shouldRepaint(_Strip oldDelegate) => false;
}

void main() {
  for (final painted in [true, false]) {
    testWidgets('focus follows the window command (painted=$painted)', (
      tester,
    ) async {
      const channel = MethodChannel('window_manager');
      final messenger = tester.binding.defaultBinaryMessenger;
      final events = <String>[];
      messenger.setMockMethodCallHandler(channel, (call) async {
        if (call.method == 'isMaximized') return false;
        events.add('implicit:${call.method}');
        return null;
      });
      addTearDown(() => messenger.setMockMethodCallHandler(channel, null));
      ViewCaptionActions actions({
        bool yellow = true,
        bool maximized = false,
      }) => ViewCaptionActions(
        viewId: tester.view.viewId,
        close: () => events.add('close'),
        minimize: yellow ? () => events.add('minimize') : null,
        zoom: () => events.add(maximized ? 'restore' : 'maximize'),
        maximized: maximized,
        startDragging: () => events.add('drag'),
      );
      final source = ValueNotifier(actions());
      addTearDown(source.dispose);
      final help = GestureDetector(
        onTap: () => events.add('help'),
        child: const Text('Help'),
      );
      Finder lamp(String label) => find.byWidgetPredicate(
        (w) => w is Semantics && w.properties.label == label,
      );
      Element target(String label) => tester.element(
        find.descendant(
          of: lamp(label),
          matching: find.byType(GestureDetector),
        ),
      );
      FocusNode focus(String label) => Focus.of(target(label));
      const bar = ValueKey('bar');
      await tester.pumpWidget(
        Directionality(
          textDirection: TextDirection.rtl,
          child: Align(
            alignment: Alignment.topCenter,
            child: SizedBox(
              key: bar,
              height: 38,
              width: double.infinity,
              child: painted
                  ? PaintedCaptionFallback(
                      original: GestureDetector(
                        child: CustomPaint(painter: _Strip()),
                      ),
                      actions: source,
                      content: help,
                    )
                  : InlineWindowCaption(viewActions: source, title: help),
            ),
          ),
        ),
      );
      await tester.pumpAndSettle();
      final content = tester.element(find.text('Help'));
      final green = focus('Maximize');
      final yellow = focus('Minimize');
      yellow.requestFocus();
      await tester.pump();
      expect(yellow.hasPrimaryFocus, isTrue);
      final prior = tester
          .widget<Semantics>(lamp('Minimize'))
          .properties
          .onTap!;
      final held = await tester.startGesture(
        tester.getCenter(lamp('Minimize')),
      );
      source.value = actions(yellow: false);
      await tester.pumpAndSettle();
      prior();
      await held.up();
      final wrongFocus = focus('Maximize').hasPrimaryFocus;
      if (wrongFocus) {
        Actions.invoke(target('Maximize'), const ActivateIntent());
      }
      debugPrint(
        'retired yellow focus transferred=$wrongFocus commands=$events',
      );
      expect(events, isEmpty);
      expect(wrongFocus, isFalse);
      expect(focus('Maximize'), same(green));
      green.requestFocus();
      await tester.pump();
      final press = await tester.startGesture(
        tester.getCenter(lamp('Maximize')),
      );
      source.value = actions(maximized: true);
      await tester.pumpAndSettle();
      await press.up();
      expect(focus('Restore'), same(green));
      expect(green.hasPrimaryFocus, isTrue);
      expect(events, isEmpty);
      Actions.invoke(target('Restore'), const ActivateIntent());
      await tester.tap(find.text('Help'));
      // The host's title-wide double-tap recognizer holds a single tap
      // until its gesture deadline. pumpAndSettle does not advance idle timers.
      await tester.pump(const Duration(milliseconds: 400));
      expect(events, ['restore', 'help']);
      expect(tester.element(find.text('Help')), same(content));
      expect(
        tester.getTopLeft(lamp('Close')).dx,
        tester.getTopLeft(find.byKey(bar)).dx + 8,
      );
      await tester.pumpWidget(const SizedBox());
      expect(tester.takeException(), isNull);
    });
  }
}
