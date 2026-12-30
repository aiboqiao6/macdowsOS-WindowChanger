import 'package:flutter/widgets.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:title_layout_fixture/inline_window_caption.dart';

void main() {
  for (final padded in [false, true]) {
    testWidgets(
      'nested command group preserves sibling keys, focus and help (padding $padded)',
      (tester) async {
        const group = ValueKey('group');
        Widget wrap(Row child) => padded
            ? Padding(
                padding: const EdgeInsetsDirectional.only(start: 7, end: 11),
                child: child,
              )
            : child;
        const red = ValueKey('red');
        const zoom = ValueKey('zoom');
        final calls = <String>[];
        final focus = FocusNode();
        addTearDown(focus.dispose);
        final actions = PaintedCaptionActions(
          viewId: tester.view.viewId,
          close: () => calls.add('close'),
          zoom: () => calls.add('zoom'),
        );
        Widget button(Key? key, String name) => GestureDetector(
          key: key,
          behavior: HitTestBehavior.opaque,
          onTap: () => calls.add(name),
          child: SizedBox(width: 64, child: Text(name)),
        );
        Future<void> show({
          bool on = true,
          bool rtl = false,
          bool missing = false,
          bool pure = false,
          bool wrong = false,
        }) => tester.pumpWidget(
          Directionality(
            textDirection: rtl ? TextDirection.rtl : TextDirection.ltr,
            child: Align(
              alignment: Alignment.topCenter,
              child: SizedBox(
                width: double.infinity,
                height: 40,
                child: InlineCaptionRow(
                  lights: on,
                  actions: actions,
                  controlGroupKey: wrong ? const ValueKey('missing') : group,
                  closeKey: red,
                  zoomKey: zoom,
                  original: Row(
                    crossAxisAlignment: CrossAxisAlignment.stretch,
                    spacing: 6,
                    children: [
                      button(red, 'menu'),
                      Expanded(
                        child: GestureDetector(
                          behavior: HitTestBehavior.opaque,
                          onPanStart: (_) => calls.add('drag'),
                          child: const Text('drag'),
                        ),
                      ),
                      wrap(
                        Row(
                          key: group,
                          mainAxisSize: MainAxisSize.min,
                          spacing: 4,
                          crossAxisAlignment: CrossAxisAlignment.stretch,
                          children: [
                            if (!missing) button(zoom, 'original-zoom'),
                            if (!pure)
                              Focus(
                                focusNode: focus,
                                child: button(null, 'help'),
                              ),
                            button(red, 'original-close'),
                          ],
                        ),
                      ),
                    ],
                  ),
                ),
              ),
            ),
          ),
        );
        Finder lamp(String label) => find.byWidgetPredicate(
          (w) => w is Semantics && w.properties.label == label,
        );
        await show(on: false);
        final help = tester.element(find.text('help'));
        final drag = tester.element(find.text('drag'));
        focus.requestFocus();
        await tester.pump();
        await show();
        final held = await tester.startGesture(tester.getCenter(lamp('Close')));
        await show(rtl: true);
        await held.up();
        expect(calls, isEmpty);
        for (final rtl in [true, false]) {
          await show(rtl: rtl);
          expect(tester.element(find.text('help')), same(help));
          expect(tester.element(find.text('drag')), same(drag));
          expect(focus.hasFocus, isTrue);
          expect(find.text('original-close'), findsNothing);
          expect(find.text('original-zoom'), findsNothing);
          expect(tester.getTopLeft(lamp('Close')).dx, 8);
          expect(tester.getTopLeft(lamp('Maximize')).dx, 28);
          if (padded) {
            final parent = find.ancestor(
              of: find.byKey(group),
              matching: find.byType(Padding),
            );
            expect(
              tester.getSize(parent).width,
              tester.getSize(find.byKey(group)).width + 18,
            );
          }
          expect(tester.getSize(find.byKey(group)).height, 40);
          await tester.tap(find.text('help'));
          await tester.tap(find.text('menu'));
          await tester.drag(find.text('drag'), const Offset(70, 0));
        }
        await tester.tap(lamp('Close'));
        await tester.tap(lamp('Maximize'));
        await show(missing: true);
        expect(lamp('Close'), findsNothing);
        await tester.tap(find.text('original-close'));
        await show(on: false);
        expect(tester.element(find.text('help')), same(help));
        await tester.tap(find.text('original-zoom'));
        await show(pure: true);
        expect(find.byKey(group), findsNothing);
        expect(
          tester.getTopRight(find.byType(Expanded)).dx,
          tester.getSize(find.byType(InlineCaptionRow)).width,
        );
        await show(wrong: true);
        expect(lamp('Close'), findsNothing);
        expect(find.text('original-close'), findsOneWidget);
        expect(calls, [
          'help',
          'menu',
          'drag',
          'help',
          'menu',
          'drag',
          'close',
          'zoom',
          'original-close',
          'original-zoom',
        ]);
      },
    );
  }

  testWidgets(
    'control-only child keeps original row identity and no trailing gap',
    (tester) async {
      const close = ValueKey('child-close');
      const zoom = ValueKey('child-zoom');
      const title = ValueKey('child-title');
      final calls = <String>[];
      Future<void> show({bool active = true, bool single = true}) =>
          tester.pumpWidget(
            Directionality(
              textDirection: TextDirection.rtl,
              child: Align(
                alignment: Alignment.topLeft,
                child: SizedBox(
                  width: single ? 480 : 46,
                  height: single ? 32 : 10,
                  child: InlineCaptionRow(
                    lights: active,
                    closeKey: close,
                    zoomKey: single ? null : zoom,
                    actions: PaintedCaptionActions(
                      viewId: tester.view.viewId,
                      close: () => calls.add('close'),
                      zoom: single ? null : () => calls.add('zoom'),
                    ),
                    original: Row(
                      key: title,
                      spacing: 6,
                      mainAxisAlignment: MainAxisAlignment.center,
                      children: [
                        if (!single) const SizedBox(key: zoom, width: 20),
                        GestureDetector(
                          key: close,
                          behavior: HitTestBehavior.opaque,
                          onTap: () => calls.add('old'),
                          child: const SizedBox(width: 20, height: 24),
                        ),
                      ],
                    ),
                  ),
                ),
              ),
            ),
          );
      Finder lamp(String label) => find.byWidgetPredicate(
        (w) => w is Semantics && w.properties.label == label,
      );
      await show(active: false);
      final original = tester.element(find.byKey(title));
      await show();
      expect(tester.element(find.byKey(title)), same(original));
      expect(tester.getTopLeft(lamp('Close')).dx, 8);
      expect(find.byKey(close), findsNothing);
      await tester.tap(lamp('Close'));
      await show(single: false);
      expect(tester.getTopLeft(lamp('Close')).dx, 6);
      expect(tester.getTopRight(lamp('Maximize')).dx, 46);
      expect(tester.getSize(lamp('Close')).width, 20);
      expect(tester.getSize(lamp('Maximize')), const Size(20, 10));
      await tester.tap(lamp('Maximize'));
      await show(active: false);
      expect(tester.element(find.byKey(title)), same(original));
      expect(lamp('Close'), findsNothing);
      await tester.tap(find.byKey(close));
      expect(calls, ['close', 'zoom', 'old']);
    },
  );

  testWidgets(
    'fixed and distributed titles keep a compact group during skin changes',
    (tester) async {
      const close = ValueKey('fixed-close');
      const min = ValueKey('fixed-min');
      const zoom = ValueKey('fixed-zoom');
      const help = ValueKey('fixed-help');
      const bar = ValueKey('business-row');
      final calls = <String>[];
      final focus = FocusNode();
      addTearDown(focus.dispose);
      final actions = PaintedCaptionActions(
        viewId: tester.view.viewId,
        close: () => calls.add('close'),
        minimize: () => calls.add('min'),
        zoom: () => calls.add('zoom'),
      );
      Finder lamp(String label) => find.byWidgetPredicate(
        (w) => w is Semantics && w.properties.label == label,
      );
      Widget original(Key key) => GestureDetector(
        key: key,
        onTap: () => calls.add('old'),
        behavior: HitTestBehavior.opaque,
        child: const SizedBox(width: 36, height: 32),
      );
      Future<void> show(
        TextDirection direction, {
        bool on = true,
        bool spread = false,
      }) => tester.pumpWidget(
        Directionality(
          textDirection: direction,
          child: Align(
            alignment: Alignment.topCenter,
            child: SizedBox(
              width: double.infinity,
              height: 40,
              child: InlineCaptionRow(
                actions: actions,
                lights: on,
                closeKey: close,
                minimizeKey: min,
                zoomKey: zoom,
                original: Row(
                  key: bar,
                  spacing: 4,
                  mainAxisAlignment: spread
                      ? MainAxisAlignment.spaceBetween
                      : MainAxisAlignment.center,
                  children: [
                    original(min),
                    if (spread)
                      const Flexible(child: Text('Tabs'))
                    else
                      const Text('Tabs'),
                    GestureDetector(
                      key: help,
                      behavior: HitTestBehavior.opaque,
                      onTap: () => calls.add('help'),
                      child: Focus(
                        focusNode: focus,
                        child: const SizedBox(width: 32, height: 32),
                      ),
                    ),
                    original(zoom),
                    original(close),
                  ],
                ),
              ),
            ),
          ),
        ),
      );
      await show(TextDirection.ltr, on: false);
      final helpElement = tester.element(find.byKey(help));
      focus.requestFocus();
      await tester.pump();
      for (final spread in [false, true]) {
        for (final dir in TextDirection.values) {
          await show(dir, spread: spread);
          final red = tester.getRect(lamp('Close'));
          final yellow = tester.getRect(lamp('Minimize'));
          final green = tester.getRect(lamp('Maximize'));
          expect(red.left, 8);
          expect(yellow.center.dx - red.center.dx, 20);
          expect(green.center.dx - yellow.center.dx, 20);
          for (final key in [close, min, zoom]) {
            expect(find.byKey(key), findsNothing);
          }
          final business = tester.getRect(find.byKey(bar));
          final controls = tester
              .getRect(find.text('Tabs'))
              .expandToInclude(tester.getRect(find.byKey(help)));
          expect(business.left, green.right + 4);
          if (spread) {
            expect(controls.left, business.left);
            expect(controls.right, business.right);
          } else {
            expect(controls.center.dx, business.center.dx);
          }
          expect(tester.element(find.byKey(help)), same(helpElement));
          expect(focus.hasFocus, isTrue);
        }
      }
      await tester.tap(find.byKey(help));
      for (final label in ['Close', 'Minimize', 'Maximize']) {
        await tester.tap(lamp(label));
      }
      await show(TextDirection.ltr, on: false);
      expect(lamp('Close'), findsNothing);
      expect(tester.element(find.byKey(help)), same(helpElement));
      await tester.tap(find.byKey(close));
      expect(calls, ['help', 'close', 'min', 'zoom', 'old']);
    },
  );

  for (final layout in ['mixed', 'spacer', 'tight', 'loose', 'between']) {
    testWidgets('$layout row keeps the lamps at the physical left', (
      tester,
    ) async {
      const close = ValueKey('originalClose');
      const help = ValueKey('help');
      final calls = <String>[];
      final focus = FocusNode();
      addTearDown(focus.dispose);
      final spec = PaintedCaptionActions(
        viewId: tester.view.viewId,
        close: () => calls.add('close'),
      );
      final red = find.byWidgetPredicate(
        (w) => w is Semantics && w.properties.label == 'Close',
      );
      Future<void> show(
        TextDirection direction,
        bool active, {
        bool wrap = false,
      }) async {
        await tester.pumpWidget(
          Directionality(
            textDirection: direction,
            child: Align(
              alignment: Alignment.topCenter,
              child: SizedBox(
                width: double.infinity,
                height: 40,
                child: InlineCaptionRow(
                  lights: active,
                  actions: spec,
                  closeKey: close,
                  original: Row(
                    spacing: 6,
                    mainAxisAlignment: layout == 'between'
                        ? MainAxisAlignment.spaceBetween
                        : MainAxisAlignment.center,
                    children: [
                      if (layout == 'mixed') const Expanded(child: SizedBox()),
                      if (layout == 'spacer')
                        const Spacer()
                      else
                        Flexible(
                          fit: layout == 'tight'
                              ? FlexFit.tight
                              : FlexFit.loose,
                          child: const Text('Page'),
                        ),
                      GestureDetector(
                        key: help,
                        behavior: HitTestBehavior.opaque,
                        onTap: () => calls.add('help'),
                        child: Focus(
                          focusNode: focus,
                          child: const SizedBox(width: 32, height: 32),
                        ),
                      ),
                      if (wrap)
                        const Flexible(
                          key: close,
                          child: Text('Original close'),
                        )
                      else
                        GestureDetector(
                          key: close,
                          behavior: HitTestBehavior.opaque,
                          onTap: () => calls.add('old'),
                          child: const SizedBox(width: 40, height: 32),
                        ),
                    ],
                  ),
                ),
              ),
            ),
          ),
        );
      }

      await show(TextDirection.ltr, false);
      final originalHelp = tester.element(find.byKey(help));
      focus.requestFocus();
      await tester.pump();
      for (final direction in TextDirection.values) {
        await show(direction, true);
        expect(red, findsOneWidget);
        expect(tester.getTopLeft(red).dx, 8);
        expect(find.byKey(close), findsNothing);
        expect(tester.element(find.byKey(help)), same(originalHelp));
        if (layout == 'between') {
          expect(
            tester
                .widget<Row>(
                  find.ancestor(
                    of: find.byKey(help),
                    matching: find.byType(Row),
                  ),
                )
                .mainAxisAlignment,
            MainAxisAlignment.spaceBetween,
          );
        }
        expect(focus.hasFocus, isTrue);
        await tester.tap(find.byKey(help));
      }
      await tester.tap(red);
      if (layout == 'mixed') {
        await show(TextDirection.ltr, true, wrap: true);
        expect(red, findsNothing);
        expect(find.text('Original close'), findsOneWidget);
        expect(tester.element(find.byKey(help)), same(originalHelp));
        expect(focus.hasFocus, isTrue);
        await show(TextDirection.ltr, true);
        expect(tester.getTopLeft(red).dx, 8);
        expect(find.byKey(close), findsNothing);
        expect(tester.element(find.byKey(help)), same(originalHelp));
      }
      await show(TextDirection.ltr, false);
      expect(red, findsNothing);
      expect(
        tester
            .widget<Row>(
              find.ancestor(of: find.byKey(help), matching: find.byType(Row)),
            )
            .mainAxisAlignment,
        layout == 'between'
            ? MainAxisAlignment.spaceBetween
            : MainAxisAlignment.center,
      );
      await tester.tap(find.byKey(close));
      expect(calls, ['help', 'help', 'close', 'old']);
    });
  }

  testWidgets(
    'custom title keeps live controls and rejects incomplete ownership',
    (tester) async {
      const red = ValueKey('red');
      const green = ValueKey('green');
      final calls = <String>[];
      final focus = FocusNode();
      addTearDown(focus.dispose);
      final lamp = find.byWidgetPredicate(
        (w) => w is Semantics && w.properties.label == 'Close',
      );
      Future<void> show({
        bool active = true,
        bool other = false,
        bool incomplete = false,
        bool missing = false,
        bool rtl = false,
        double spacing = 0,
        MainAxisAlignment alignment = MainAxisAlignment.start,
      }) async {
        await tester.pumpWidget(
          Directionality(
            textDirection: rtl ? TextDirection.rtl : TextDirection.ltr,
            child: Align(
              alignment: Alignment.topCenter,
              child: SizedBox(
                width: double.infinity,
                height: 40,
                child: InlineCaptionRow(
                  lights: active,
                  closeKey: red,
                  zoomKey: missing ? const ValueKey('missing') : green,
                  actions: PaintedCaptionActions(
                    viewId: tester.view.viewId + (other ? 1 : 0),
                    close: () => calls.add('close'),
                    zoom: incomplete ? null : () => calls.add('zoom'),
                  ),
                  original: Row(
                    spacing: spacing,
                    mainAxisAlignment: alignment,
                    children: [
                      GestureDetector(
                        key: green,
                        behavior: HitTestBehavior.opaque,
                        onTap: () => calls.add('oldZoom'),
                        child: const SizedBox(width: 40, height: 40),
                      ),
                      GestureDetector(
                        key: const ValueKey('help'),
                        behavior: HitTestBehavior.opaque,
                        onTap: () => calls.add('help'),
                        child: const SizedBox(width: 30, height: 40),
                      ),
                      Expanded(
                        child: GestureDetector(
                          behavior: HitTestBehavior.opaque,
                          onPanStart: (_) => calls.add('drag'),
                          child: Focus(
                            focusNode: focus,
                            child: const Text('Title'),
                          ),
                        ),
                      ),
                      GestureDetector(
                        key: red,
                        behavior: HitTestBehavior.opaque,
                        onTap: () => calls.add('oldClose'),
                        child: const SizedBox(width: 40, height: 40),
                      ),
                    ],
                  ),
                ),
              ),
            ),
          ),
        );
      }

      await show(active: false);
      final title = tester.element(find.text('Title'));
      focus.requestFocus();
      await tester.pump();
      await show();
      expect(tester.element(find.text('Title')), same(title));
      expect(focus.hasFocus, isTrue);
      expect(find.byKey(green), findsNothing);
      expect(find.byKey(red), findsNothing);
      final help = find.byKey(const ValueKey('help'));
      final helpElement = tester.element(help);
      for (final rtl in [false, true]) {
        await show(rtl: rtl, spacing: 8, alignment: MainAxisAlignment.end);
        expect(lamp, findsOneWidget);
        expect(tester.getTopLeft(lamp).dx, 8);
        expect(find.byKey(red), findsNothing);
        expect(find.byKey(green), findsNothing);
        expect(tester.element(help), same(helpElement));
        expect(tester.element(find.text('Title')), same(title));
        expect(focus.hasFocus, isTrue);
        final row = tester.widget<Row>(
          find.ancestor(of: help, matching: find.byType(Row)),
        );
        expect(row.spacing, 8);
        expect(row.mainAxisAlignment, MainAxisAlignment.end);
        await tester.tap(help);
      }
      expect(calls, ['help', 'help']);
      calls.clear();
      await show();
      await tester.drag(find.text('Title'), const Offset(85, 0));
      final down = await tester.startGesture(tester.getCenter(lamp));
      await show(rtl: true);
      await down.up();
      expect(calls, ['drag']);
      await tester.tap(lamp);
      expect(calls, ['drag', 'close']);
      for (final state in ['other', 'incomplete', 'missing', 'disabled']) {
        await show(
          other: state == 'other',
          incomplete: state == 'incomplete',
          missing: state == 'missing',
          active: state != 'disabled',
        );
        expect(lamp, findsNothing);
        expect(find.byKey(green), findsOneWidget);
        expect(find.byKey(red), findsOneWidget);
        expect(focus.hasFocus, isTrue);
      }
      await tester.tap(find.byKey(red));
      expect(calls, ['drag', 'close', 'oldClose']);
    },
  );
}
