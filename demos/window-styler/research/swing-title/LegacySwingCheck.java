import java.awt.*;
import java.awt.event.*;
import java.io.*;
import javax.swing.*;
import javax.swing.border.AbstractBorder;
import javax.swing.plaf.basic.BasicInternalFrameUI;
import org.macdows.title.SwingTitle;
import org.macdows.title.WindowPressCheck;

// The Java 8 JConsole distribution uses a class path, not a module path.
// Observe its real connection dialog without selecting a process or connecting.
public final class LegacySwingCheck extends AbstractBorder {
    static PrintWriter log;
    static boolean seen;
    final JInternalFrame frame;
    final JComponent pane;
    final Component strip;
    final JButton red;
    final int phase;
    boolean pending;

    static void check(boolean value, String reason) {
        if (!value) throw new AssertionError(reason);
    }

    static Component child(Container parent, String name) {
        for (Component item : parent.getComponents()) if (name.equals(item.getName())) return item;
        return null;
    }

    public static void premain(String dir) throws IOException {
        log = new PrintWriter(new File(dir, "result.log"), "UTF-8");
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> {
            error.printStackTrace(log);
            log.close();
            System.exit(1);
        });
        log.println("runtime=" + System.getProperty("java.runtime.version"));
        Toolkit.getDefaultToolkit().addAWTEventListener(event -> {
            if (seen || !(event instanceof HierarchyEvent)) return;
            HierarchyEvent change = (HierarchyEvent) event;
            if ((change.getChangeFlags() & HierarchyEvent.SHOWING_CHANGED) == 0 ||
                    !(change.getComponent() instanceof JInternalFrame)) return;
            JInternalFrame dialog = (JInternalFrame) change.getComponent();
            if (dialog.getParent() instanceof JDesktopPane && dialog.isShowing()) {
                seen = true;
                new LegacySwingCheck(dialog, 0);
            }
        }, AWTEvent.HIERARCHY_EVENT_MASK);
    }

    LegacySwingCheck(JInternalFrame dialog, int step) {
        frame = dialog;
        phase = step;
        pane = ((BasicInternalFrameUI) dialog.getUI()).getNorthPane();
        strip = child(pane, "WindowChanger.Lights");
        log.println("phase=" + step + " title=" + pane.getClass().getName() +
                " layout=" + pane.getLayout().getClass().getName());
        log.flush();
        check(strip instanceof Container, "missing strip at showing or reflow");
        red = (JButton) child((Container) strip, "WindowChanger.CLOSE");
        check(red != null && red.isEnabled(), "close unavailable");
        pane.setBorder(BorderFactory.createCompoundBorder(pane.getBorder(), this));
    }

    @Override public void paintBorder(Component c, Graphics g, int x, int y, int w, int h) {
        if (pending || !frame.isShowing() || pane.isPaintingForPrint()) return;
        check(strip.isShowing() && red.isShowing() && red.getWidth() > 0 && red.getHeight() > 0 &&
            strip.getX() == pane.getInsets().left && red.getX() == 8, "left edge at paint");
        int suppressed = 0;
        for (Component item : pane.getComponents()) {
            if (item instanceof JLabel) check(item.isShowing() && item.isEnabled(), "system menu");
            if (item instanceof JButton) {
                check(!item.isEnabled() && !item.isVisible(), "active original");
                ++suppressed;
            }
        }
        check(suppressed > 0, "no original caption buttons");
        log.println("first paint left=" + strip.getX() + " originals suppressed=" + suppressed +
            " ltr=" + pane.getComponentOrientation().isLeftToRight());
        log.flush();
        pending = true;
        EventQueue.invokeLater(this::advance);
    }

    static int watches() {
        int n = 0;
        for (AWTEventListener listener : Toolkit.getDefaultToolkit().getAWTEventListeners(AWTEvent.WINDOW_STATE_EVENT_MASK)) {
            if (listener instanceof AWTEventListenerProxy) listener = ((AWTEventListenerProxy)listener).getListener();
            if (listener.getClass().getName().startsWith("org.macdows.title.")) ++n;
        }
        return n;
    }

    // Test the installed button UI's mouse handlers. No desktop pointer input.
    void mouse(int id) {
        int modifiers = id == MouseEvent.MOUSE_PRESSED ? InputEvent.BUTTON1_DOWN_MASK : 0;
        red.dispatchEvent(new MouseEvent(red, id, System.currentTimeMillis(), modifiers,
            red.getWidth() / 2, red.getHeight() / 2, 1, false, MouseEvent.BUTTON1));
    }

    void modalInput(Window owner) throws ReflectiveOperationException {
        int[] calls = {0, 0};
        javax.accessibility.AccessibleAction cached = red.getAccessibleContext().getAccessibleAction();
        String[] scope = {null};
        javax.swing.event.InternalFrameListener closing = new javax.swing.event.InternalFrameAdapter() {
            @Override public void internalFrameClosing(javax.swing.event.InternalFrameEvent e) { ++calls[1]; }
        };
        AWTEventListener confirm = e -> {
            if (e.getID() != WindowEvent.WINDOW_OPENED || !(e.getSource() instanceof JDialog)) return;
            JDialog dialog = (JDialog)e.getSource();
            if (dialog.getOwner() != owner || !dialog.isModal() || !"Title check".equals(dialog.getTitle())) return;
            JButton ok = dialog.getRootPane().getDefaultButton();
            check(ok != null && ok.isEnabled() && ok.isShowing(), "inspector OK unavailable");
            if (calls[0] == 1) {
                check(dialog.isShowing() && !red.getModel().isPressed(), "inspector input state");
                check(cached.doAccessibleAction(0), "cached action unavailable");
                scope[0] = dialog.getModalityType() + " ownerEnabled=" + owner.isEnabled();
                check(calls[1] == 0 && frame.isShowing() && red == child((Container)strip, "WindowChanger.CLOSE") &&
                    !red.getModel().isPressed() && !red.getModel().isArmed() && watches() == 0 &&
                    ok.isShowing() && ok.isEnabled(), "blocked inspector command");
            }
            ++calls[0];
            ok.doClick(0);
        };
        Runnable message = (Runnable)Class.forName("sun.tools.jconsole.inspector.ThreadDialog")
            .getConstructor(Component.class, Object.class, String.class, int.class)
            .newInstance(owner, "Local title check", "Title check", JOptionPane.INFORMATION_MESSAGE);
        frame.addInternalFrameListener(closing);
        Toolkit.getDefaultToolkit().addAWTEventListener(confirm, AWTEvent.WINDOW_EVENT_MASK);
        try {
            check(watches() == 0, "unexpected listener before press");
            mouse(MouseEvent.MOUSE_PRESSED);
            check(red.getModel().isArmed() && red.getModel().isPressed() && watches() == 1, "missing mouse press");
            message.run();
            boolean cancelled = !red.getModel().isArmed() && !red.getModel().isPressed();
            mouse(MouseEvent.MOUSE_RELEASED);
            log.println("inspector OK=" + calls[0] + " cancelled=" + cancelled + " stale close=" + calls[1] +
                " listeners=" + watches() + " ui=" + red.getUI().getClass().getName());
            check(cancelled && calls[0] == 1 && calls[1] == 0 && frame.isShowing() && watches() == 0 &&
                red == child((Container)strip, "WindowChanger.CLOSE") && red.isShowing(), "stale mouse command");
            // Open a separate prompt with no pending press. An old accessible
            // reference can still request a new click during its modal loop.
            message.run();
            check(calls[0] == 2 && scope[0] != null && calls[1] == 0 && frame.isShowing() &&
                red == child((Container)strip, "WindowChanger.CLOSE") && red.isShowing() && watches() == 0, "inspector second prompt");
            log.println("inspector access " + scope[0] + " close=" + calls[1] + " OK=" + calls[0] +
                " listeners=" + watches());
            mouse(MouseEvent.MOUSE_PRESSED);
            check(red.getModel().isPressed() && watches() == 1, "owner press missing");
            try {
                owner.setEnabled(false);
                mouse(MouseEvent.MOUSE_RELEASED);
                red.doClick(0);
            } finally { owner.setEnabled(true); }
            check(calls[1] == 0 && watches() == 0, "disabled owner accepted release");
            if (WindowPressCheck.enabled()) {
                mouse(MouseEvent.MOUSE_PRESSED);
                WindowPressCheck.expect(1);
                owner.setEnabled(false);
                owner.setEnabled(true);
                mouse(MouseEvent.MOUSE_RELEASED);
                WindowPressCheck.expect(0);
                check(calls[1] == 0 && watches() == 0, "silent owner change accepted release");
                log.println("native owner disable round trip stale=0 observers=0");
            }
            mouse(MouseEvent.MOUSE_PRESSED);
            check(red.getModel().isPressed() && watches() == 1, "document press missing");
            frame.setEnabled(false);
            frame.setEnabled(true);
            mouse(MouseEvent.MOUSE_RELEASED);
            check(calls[1] == 0 && watches() == 0, "document round trip accepted release");
            mouse(MouseEvent.MOUSE_PRESSED);
            check(red.getModel().isPressed() && watches() == 1, "header press missing");
            pane.setEnabled(false);
            try {
                check(!red.isEnabled() && !red.getModel().isPressed() && watches() == 0, "header still active");
                red.doClick(0);
            } finally { pane.setEnabled(true); }
            mouse(MouseEvent.MOUSE_RELEASED);
            check(red.isEnabled() && calls[1] == 0 && watches() == 0, "header stale release");
            log.println("disabled title stale close=" + calls[1] + " listeners=" + watches());
            log.println("disabled owner and document stale close=" + calls[1] + " listeners=" + watches());
            mouse(MouseEvent.MOUSE_PRESSED);
            mouse(MouseEvent.MOUSE_RELEASED);
            check(calls[1] == 1 && watches() == 0, "fresh mouse command");
            log.println("PASS installed Swing Java 8 mouse release after inspector and fresh close");
        } finally {
            frame.removeInternalFrameListener(closing);
            Toolkit.getDefaultToolkit().removeAWTEventListener(confirm);
        }
    }

    void advance() {
        if (phase < 2) {
            frame.applyComponentOrientation(phase == 0 ? ComponentOrientation.RIGHT_TO_LEFT :
                ComponentOrientation.LEFT_TO_RIGHT);
            new LegacySwingCheck(frame, phase + 1);
            frame.revalidate();
            frame.repaint();
            return;
        }
        Window owner = SwingUtilities.getWindowAncestor(frame);
        if (Boolean.getBoolean("wc.inspectModal")) {
            try { modalInput(owner); }
            catch (ReflectiveOperationException e) { throw new AssertionError(e); }
        } else red.doClick(0);
        check(!frame.isShowing() && owner.isShowing(), "original close did not isolate dialog");
        SwingTitle.stop();
        check(child(pane, "WindowChanger.Lights") == null, "detach");
        log.println("PASS installed Swing Java 8 first paints, mirror, original close and detach");
        log.close();
        System.exit(0);
    }
}
