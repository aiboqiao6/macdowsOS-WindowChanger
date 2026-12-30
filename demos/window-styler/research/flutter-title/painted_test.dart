import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:title_layout_fixture/inline_window_caption.dart';

class _Strip extends CustomPainter {
  int paints = 0;
  @override
  void paint(Canvas canvas, Size size) {
    paints++;
    canvas.drawColor(const Color(0xff303030), BlendMode.src);
  }

  @override
  bool shouldRepaint(_Strip oldDelegate) => false;
}

class _Commands extends ValueNotifier<PaintedCaptionActions?> {
  _Commands() : super(null);
  bool get observed => hasListeners;
}

void main() {
  testWidgets('painted strip switches atomically and retires pending input', (
    tester,
  ) async {
    final view = tester.view.viewId;
    final events = <String>[];
    final brush = _Strip();
    final commands = _Commands();
    final parent = PaintedCaptionActions(
      viewId: view,
      close: () => events.add('close'),
      minimize: () => events.add('min'),
      zoom: () => events.add('max'),
    );
    final child = PaintedCaptionActions(
      viewId: view,
      close: () => events.add('child'),
    );
    final key = GlobalKey();
    Widget host({
      bool rtl = false,
      bool embedded = false,
      double width = 500,
      double height = 40,
    }) => Directionality(
      textDirection: rtl ? TextDirection.rtl : TextDirection.ltr,
      child: Center(
        child: SizedBox(
          width: width,
          height: height,
          key: key,
          child: PaintedCaptionFallback(
            actions: commands,
            original: GestureDetector(
              key: const ValueKey('stock'),
              behavior: HitTestBehavior.opaque,
              onTap: () => events.add('stock'),
              child: CustomPaint(
                painter: brush,
                child: embedded ? const Text('menu') : null,
              ),
            ),
            content: GestureDetector(
              behavior: HitTestBehavior.opaque,
              onPanStart: (_) => events.add('drag'),
              onTap: () => events.add('help'),
              child: const Text('Help'),
            ),
          ),
        ),
      ),
    );
    final stock = find.byKey(const ValueKey('stock'));
    Finder light(String name) => find.byWidgetPredicate(
      (w) => w is Semantics && w.properties.label == name,
    );
    final red = light('Close');
    final help = find.text('Help');
    commands.value = parent;
    await tester.pumpWidget(host());
    expect(brush.paints, 0);
    expect(stock, findsNothing);
    expect(tester.getTopLeft(red).dx, tester.getTopLeft(find.byKey(key)).dx + 8);
    await tester.tap(light('Minimize'));
    await tester.tap(light('Maximize'));
    await tester.tap(help);
    await tester.drag(help, const Offset(90, 0));
    expect(events, ['min', 'max', 'help', 'drag']);
    final oldTap = tester.widget<Semantics>(red).properties.onTap!;
    final down = await tester.startGesture(tester.getCenter(red));
    commands.value = child;
    commands.value = parent;
    oldTap();
    await tester.pump();
    await down.up();
    expect(events.length, 4);
    final oldContent = tester.element(help);
    commands.value = child;
    await tester.pumpWidget(host(rtl: true));
    expect(tester.element(help), same(oldContent));
    expect(tester.getTopLeft(red).dx, tester.getTopLeft(find.byKey(key)).dx + 8);
    expect(light('Minimize'), findsNothing);
    expect(light('Maximize'), findsNothing);
    await tester.tap(red);
    expect(events.last, 'child');
    commands.value = null;
    await tester.pump();
    expect(red, findsNothing);
    await tester.tap(stock);
    oldTap();
    expect(events.sublist(4), ['child', 'stock']);
    commands.value = PaintedCaptionActions(
      viewId: view + 1,
      close: () => events.add('wrong'),
    );
    await tester.pump();
    expect(stock, findsOneWidget);
    commands.value = parent;
    await tester.pumpWidget(host(embedded: true));
    expect(find.text('menu'), findsOneWidget);
    expect(red, findsNothing);
    await tester.pumpWidget(host(height: 17));
    expect(stock, findsNothing);
    expect(tester.getSize(red).height, 17);
    await tester.pumpWidget(host(width: 66));
    expect(tester.getSize(red).width, 20);
    expect(tester.getSize(help).width, greaterThan(0));
    await tester.pumpWidget(host(width: 50));
    expect(stock, findsOneWidget);
    await tester.pumpWidget(host());
    await tester.tap(red);
    expect(events.last, 'close');
    await tester.pumpWidget(const SizedBox());
    expect(commands.observed, isFalse);
    commands.dispose();
  });
  testWidgets(
    'painted caption keeps business state across takeover and restore',
    (tester) async {
      final actions = _Commands();
      final brush = _Strip();
      final key = GlobalKey();
      final second = GlobalKey();
      final history = <String>[];
      final spec = PaintedCaptionActions(
        viewId: tester.view.viewId,
        close: () => history.add('close'),
        minimize: () => history.add('min'),
      );
      final focus = FocusNode();
      Widget host(Key businessKey, {bool mismatch = false, bool rtl = false}) {
        final business = Focus(
          key: businessKey,
          focusNode: focus,
          child: GestureDetector(
            onTap: () => history.add('help'),
            onPanStart: (_) => history.add('drag'),
            behavior: HitTestBehavior.opaque,
            child: const Text('Help'),
          ),
        );
        return Directionality(
          textDirection: rtl ? TextDirection.rtl : TextDirection.ltr,
          child: SizedBox.expand(
            child: PaintedCaptionFallback(
              original: GestureDetector(
                onTap: () => history.add('stock'),
                child: CustomPaint(foregroundPainter: brush, child: business),
              ),
              actions: actions,
              content: mismatch ? const Text('other') : business,
            ),
          ),
        );
      }

      final red = find.byWidgetPredicate(
        (w) => w is Semantics && w.properties.label == 'Close',
      );
      await tester.pumpWidget(host(key));
      focus.requestFocus();
      await tester.pump();
      final original = key.currentContext;
      expect(original, isNotNull);
      final stockPaints = brush.paints;
      expect(stockPaints, greaterThan(0));
      actions.value = spec;
      await tester.pump();
      expect(key.currentContext, same(original));
      expect(focus.hasFocus, isTrue);
      expect(brush.paints, stockPaints);
      expect(tester.getTopLeft(red).dx, 8);
      await tester.tap(find.text('Help'));
      await tester.drag(find.text('Help'), const Offset(80, 0));
      await tester.tap(red);
      expect(history, ['help', 'drag', 'close']);
      await tester.pumpWidget(host(key, rtl: true));
      expect(tester.getTopLeft(red).dx, 8);
      expect(key.currentContext, same(original));
      actions.value = null;
      await tester.pump();
      expect(key.currentContext, same(original));
      expect(brush.paints, greaterThan(stockPaints));
      expect(focus.hasFocus, isTrue);
      actions.value = spec;
      await tester.pump();
      final hold = await tester.startGesture(tester.getCenter(red));
      await tester.pumpWidget(host(second, rtl: true));
      await hold.up();
      expect(history.length, 3);
      await tester.pumpWidget(host(second, mismatch: true));
      expect(red, findsNothing);
      expect(find.text('Help'), findsOneWidget);
      await tester.pumpWidget(host(const ValueKey('local')));
      expect(red, findsNothing);
      await tester.pumpWidget(const SizedBox());
      focus.dispose();
      actions.dispose();
    },
  );
}
