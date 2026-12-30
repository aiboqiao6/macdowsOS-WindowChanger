import java.awt.*;
import java.awt.event.*;
import java.nio.file.Path;
import javax.swing.*;
import org.macdows.title.SwingTitle;

/** The installed JConsole inspector owns the modal loop and creates the real option pane. */
public class JConsoleDialogCheck extends MetalRootCheck {
    static int shown, closing, accepted;
    static JButton expired;

    static void observe(JRootPane root, Runnable nextStep) {
        var group = strip(root);
        require(group != null && group.getBorder() == null, "title not ready");
        group.setBorder(new javax.swing.border.AbstractBorder() {
            boolean first = true;
            @Override public void paintBorder(Component c, Graphics g, int x, int y, int w, int h) {
                if (!first || group.isPaintingForPrint()) return;
                first = false;
                check(root);
                require(root.getDefaultButton() != null && root.getDefaultButton().isShowing(), "missing OK");
                log(phase + " first paint style=" + root.getWindowDecorationStyle() +
                    " group=" + group.getBounds() + " title=" + title(root).getBounds() +
                    " body=" + root.getContentPane().getBounds());
                EventQueue.invokeLater(nextStep);
            }
        });
    }

    static void showing(AWTEvent event) {
        if (!(event instanceof HierarchyEvent e) || (e.getChangeFlags() & HierarchyEvent.SHOWING_CHANGED) == 0 ||
            !(e.getComponent() instanceof JDialog d) || !d.isShowing()) return;
        dialog = d;
        ++shown;
        var root = d.getRootPane();
        require(d.isModal() && d.isUndecorated() && d.getOwner() == frame && d.isResizable(), "ownership");
        require(root.getWindowDecorationStyle() == (shown == 1 ? JRootPane.ERROR_DIALOG :
            JRootPane.INFORMATION_DIALOG), "unexpected option pane style");
        var stock = original(title(root), "CloseAction");
        require(strip(root) != null && !stock.isVisible() && !stock.isEnabled() &&
            !stock.getModel().isEnabled(), "original on first showing");
        d.addWindowListener(new WindowAdapter() {
            @Override public void windowClosing(WindowEvent e) { ++closing; }
        });
        observe(root, () -> {
            if (shown == 1) {
                var old = light(root, "CLOSE");
                var ok = root.getDefaultButton();
                phase = "error RTL";
                d.applyComponentOrientation(ComponentOrientation.RIGHT_TO_LEFT);
                root.updateUI();
                old.doClick(0);
                require(d.isShowing() && closing == 0 && ok == root.getDefaultButton(), "stale click or lost OK");
                observe(root, () -> {
                    expired = light(root, "CLOSE");
                    expired.doClick(0);
                    require(closing == 1 && !d.isShowing(), "original close action");
                });
            } else {
                expired.doClick(0);
                require(closing == 1 && d.isShowing(), "prior dialog closed new message");
                var ok = root.getDefaultButton();
                ok.addActionListener(a -> ++accepted);
                var red = light(root, "CLOSE");
                SwingTitle.stop();
                require(strip(root) == null && stock.isVisible() && stock.isEnabled(), "rollback");
                red.doClick(0);
                require(d.isShowing() && ok == root.getDefaultButton(), "stopped action");
                ok.doClick(0);
            }
        });
    }

    static void runDialogs() {
        try {
            var app = Class.forName("sun.tools.jconsole.JConsole");
            var message = Class.forName("sun.tools.jconsole.inspector.ThreadDialog").getConstructor(
                Component.class, Object.class, String.class, int.class);
            log("JDK=" + Runtime.version() + " module=" + app.getModule().getName());
            frame = (JFrame)app.getConstructor(boolean.class).newInstance(false);
            frame.setSize(640, 420);
            frame.setVisible(true);
            var menu = frame.getJMenuBar();
            require(strip(frame.getRootPane()) == null && !frame.isUndecorated(), "system owner");
            JDialog.setDefaultLookAndFeelDecorated(true);
            Toolkit.getDefaultToolkit().addAWTEventListener(JConsoleDialogCheck::showing, AWTEvent.HIERARCHY_EVENT_MASK);
            for (int type : new int[]{JOptionPane.ERROR_MESSAGE, JOptionPane.INFORMATION_MESSAGE}) {
                phase = shown == 0 ? "error" : "information";
                ((Runnable)message.newInstance(frame, "Local inspector message", "Inspector", type)).run();
                require(dialog != null && !dialog.isShowing() && frame.isShowing() && menu == frame.getJMenuBar()
                    && menu.isShowing() && menu.getMenu(0).isEnabled(), "owner after modal loop");
                dialog.dispose();
            }
            require(shown == 2 && closing == 1 && accepted == 1, "command counts");
            frame.dispose();
            log("PASS Metal JConsole owned dialogs: error close=1, information OK=1, stale=0, owner menu retained");
            System.exit(0);
        } catch (Throwable t) { fail(t); }
    }

    public static void main(String[] args) {
        out = Path.of(args[0]);
        Thread.setDefaultUncaughtExceptionHandler((t, error) -> fail(error));
        EventQueue.invokeLater(JConsoleDialogCheck::runDialogs);
    }
}
