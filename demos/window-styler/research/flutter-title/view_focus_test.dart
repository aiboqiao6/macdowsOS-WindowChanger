import 'dart:ui' show ViewFocusDirection, ViewFocusEvent, ViewFocusState;

import 'package:flutter/services.dart' show LogicalKeyboardKey;
import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:title_layout_fixture/inline_window_caption.dart';

void main() {
  testWidgets('only an uninterrupted press in this view may close', (
    tester,
  ) async {
    const close = ValueKey('original close');
    final calls = <String>[];
    final view = tester.view.viewId;
    final red = find.byWidgetPredicate(
      (w) => w is Semantics && w.properties.label == 'Close',
    );
    await tester.pumpWidget(
      Directionality(
        textDirection: TextDirection.ltr,
        child: Align(
          alignment: Alignment.topCenter,
          child: SizedBox(
            width: double.infinity,
            height: 40,
            child: InlineCaptionRow(
              closeKey: close,
              actions: PaintedCaptionActions(
                viewId: view,
                close: () => calls.add('close'),
              ),
              original: const Row(
                children: [
                  Expanded(child: Text('Document')),
                  SizedBox(key: close, width: 40),
                ],
              ),
            ),
          ),
        ),
      ),
    );
    void transition(int id) {
      for (final state in [ViewFocusState.unfocused, ViewFocusState.focused]) {
        tester.binding.handleViewFocusChanged(
          ViewFocusEvent(
            viewId: id,
            state: state,
            direction: ViewFocusDirection.undefined,
          ),
        );
      }
    }

    final dot = find.descendant(of: red, matching: find.byType(DecoratedBox));
    Color? tint() => (tester.widget<DecoratedBox>(dot).decoration as BoxDecoration).color;
    tester.binding.handleViewFocusChanged(
      ViewFocusEvent(viewId: view, state: ViewFocusState.unfocused, direction: ViewFocusDirection.undefined),
    );
    await tester.pump();
    expect(tint(), const Color(0xffb5b5b5));
    final gesture = await tester.startGesture(tester.getCenter(red));
    await tester.pump();
    expect(tint(), isNot(const Color(0xffb5b5b5)));
    expect(tester.widget<CustomPaint>(find.descendant(of: dot, matching: find.byType(CustomPaint))).painter, isNotNull);
    await gesture.up();
    await tester.pump();
    expect(calls, ['close']);
    calls.clear();
    transition(view);
    await tester.pump();
    expect(tint(), const Color(0xffff5f57));

    final results = <String, List<String>>{};
    for (final interruption in [
      'other view',
      'this view',
      'app',
      'unchanged metrics',
      'resize',
      'scale',
      'brightness',
      'escape',
      'other key',
      'fresh',
    ]) {
      final press = await tester.startGesture(tester.getCenter(red));
      if (interruption == 'app') {
        tester.binding.handleAppLifecycleStateChanged(
          AppLifecycleState.inactive,
        );
        tester.binding.handleAppLifecycleStateChanged(
          AppLifecycleState.resumed,
        );
      } else if (interruption == 'unchanged metrics') {
        tester.binding.handleMetricsChanged();
      } else if (interruption == 'resize') {
        final size = tester.view.physicalSize;
        tester.view.physicalSize = Size(size.width + 80, size.height);
        tester.view.resetPhysicalSize();
      } else if (interruption == 'scale') {
        tester.view.devicePixelRatio = tester.view.devicePixelRatio + 0.5;
        tester.view.resetDevicePixelRatio();
      } else if (interruption == 'brightness') {
        final platform = tester.platformDispatcher;
        platform.platformBrightnessTestValue =
            platform.platformBrightness == Brightness.dark
            ? Brightness.light
            : Brightness.dark;
        platform.clearPlatformBrightnessTestValue();
      } else if (interruption == 'escape') {
        await tester.sendKeyEvent(LogicalKeyboardKey.escape);
      } else if (interruption == 'other key') {
        await tester.sendKeyEvent(LogicalKeyboardKey.keyA);
      } else if (interruption != 'fresh') {
        transition(interruption == 'this view' ? view : view + 1);
      }
      // Release before the next frame, even when focus already returned.
      await press.up();
      await tester.pump();
      debugPrint('$interruption: $calls');
      results[interruption] = List.of(calls);
      calls.clear();
    }
    expect(results, {
      'other view': ['close'],
      'this view': <String>[],
      'app': <String>[],
      'unchanged metrics': ['close'],
      'resize': <String>[],
      'scale': <String>[],
      'brightness': <String>[],
      'escape': <String>[],
      'other key': ['close'],
      'fresh': ['close'],
    });
  });
}
