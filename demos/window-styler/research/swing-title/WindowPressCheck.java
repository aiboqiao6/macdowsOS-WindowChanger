package org.macdows.title;

public final class WindowPressCheck {
    public static boolean enabled() { return Boolean.getBoolean("wc.windowPress"); }
    public static void expect(int count) {
        if (!enabled()) return;
        int actual = WindowPress.activeCount();
        if (actual != count) throw new AssertionError("Peer observers " + actual + ", expected " + count);
    }
    private WindowPressCheck() {}
}
