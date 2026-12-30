// Exercise the public plugin without linking WindowChanger into Dart.
import 'dart:async';
import 'package:flutter/material.dart';
import 'package:window_manager/window_manager.dart';

class _FrameObserver with WindowListener {
  final minimized = Completer<void>();
  final restored = Completer<void>();

  @override
  void onWindowMinimize() {
    if (!minimized.isCompleted) minimized.complete();
  }

  @override
  void onWindowRestore() {
    if (!restored.isCompleted) restored.complete();
  }
}

Future<void> _switchWhileMinimized(ValueNotifier<bool> chrome, bool custom) async {
  final observer = _FrameObserver();
  windowManager.addListener(observer);
  try {
    await windowManager.minimize();
    await observer.minimized.future.timeout(const Duration(seconds: 2));
    await windowManager.setTitleBarStyle(
        custom ? TitleBarStyle.hidden : TitleBarStyle.normal);
    chrome.value = custom;
    // The engine may suspend frame callbacks while minimized.
    await windowManager.setTitle(custom ? 'iconic-client' : 'iconic-system');
    await windowManager.restore();
    await observer.restored.future.timeout(const Duration(seconds: 2));
    await WidgetsBinding.instance.endOfFrame;
    await windowManager.setTitle(custom ? 'returned-client' : 'returned-system');
  } finally {
    windowManager.removeListener(observer);
  }
}

class _CloseObserver with WindowListener {
  final received = Completer<void>();
  int attempts = 0;
  @override
  void onWindowClose() {
    attempts++;
    if (!received.isCompleted) received.complete();
  }
}

Future<void> main(List<String> args) async {
  final child = args.single == 'child';
  WidgetsFlutterBinding.ensureInitialized();
  await windowManager.ensureInitialized();
  await windowManager.waitUntilReadyToShow(WindowOptions(
    titleBarStyle: child ? TitleBarStyle.hidden : TitleBarStyle.normal,
    windowButtonVisibility: !child,
  ));
  final chrome = ValueNotifier(child);
  final editor = TextEditingController(text: 'Draft');
  final action = GlobalKey();
  runApp(MaterialApp(
    home: Scaffold(
      body: Column(children: [
        ValueListenableBuilder<bool>(
          valueListenable: chrome,
          builder: (_, custom, _) => custom
              ? const WindowCaption(title: Text('Own window commands'))
              : const SizedBox.shrink(),
        ),
        TextField(controller: editor),
        ElevatedButton(
          key: action,
          onPressed: () => editor.text += '!',
          child: const Text('Apply'),
        ),
      ]),
    ),
  ));
  await WidgetsBinding.instance.waitUntilFirstFrameRasterized;
  await windowManager.setTitle(child ? 'initial-client' : 'initial-system');
  if (!child && args.single != 'fixed') {
    await _switchWhileMinimized(chrome, true);
    await _switchWhileMinimized(chrome, false);
    await windowManager.setMaximizable(false);
    await windowManager.setTitle('no-maximize');
    // window_manager itself restores both resizing and maximizing on exit.
    await windowManager.setFullScreen(true);
    await windowManager.setTitle('fullscreen');
    await windowManager.setFullScreen(false);
    await windowManager.setTitle('restore-system');
  }
  if (!child) {
    await windowManager.setAsFrameless();
    chrome.value = true;
    await WidgetsBinding.instance.endOfFrame;
    await windowManager.setTitle('own-frame');
  }
  await windowManager.setTitleBarStyle(TitleBarStyle.normal);
  chrome.value = false;
  await WidgetsBinding.instance.endOfFrame;
  await windowManager.setTitle('system-again');
  if (child) {
    await windowManager.setMinimizable(false);
    await windowManager.setMaximizable(false);
    final observer = _CloseObserver();
    windowManager.addListener(observer);
    await windowManager.setPreventClose(true);
    await windowManager.setClosable(false);
    await windowManager.setTitle('blocked-close');
    await windowManager.setClosable(true);
    await windowManager.setTitle('veto-close');
    await observer.received.future.timeout(const Duration(seconds: 3));
    await windowManager.setPreventClose(false);
    windowManager.removeListener(observer);
    if (observer.attempts != 1) throw StateError('Unexpected close count');
  }
  (action.currentWidget! as ElevatedButton).onPressed!();
  if (editor.text != 'Draft!') throw StateError('Lost body command');
  await windowManager.setTitle(child ? 'child-ready' : 'owner-ready');
}
