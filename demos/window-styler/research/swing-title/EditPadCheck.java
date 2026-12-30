import java.awt.*;
import java.awt.event.*;
import java.nio.file.*;
import java.util.function.Consumer;
import javax.swing.*;

/** Exercises the installed jdk.editpad module. The check alone opts into Metal decorations. */
public final class EditPadCheck extends MetalRootCheck {
    private static int saves, windows;
    private static boolean decorated;
    private static final boolean baseline = Boolean.getBoolean("wc.baseline");
    private static String selection(JTextArea text) {
        return text.getSelectionStart() + "-" + text.getSelectionEnd();
    }

    private static <T extends Component> T inside(Container parent, Class<T> type) {
        for (Component c : parent.getComponents()) {
            if (type.isInstance(c)) return type.cast(c);
            if (c instanceof Container container) {
                T found = inside(container, type);
                if (found != null) return found;
            }
        }
        return null;
    }

    static JButton action(int mnemonic) {
        for (Component row : frame.getContentPane().getComponents())
            if (row instanceof JPanel panel)
                for (Component c : panel.getComponents())
                    if (c instanceof JButton b && b.getMnemonic() == mnemonic) return b;
        throw new AssertionError("missing editor action " + mnemonic);
    }

    static void observe(String name, Runnable after) {
        var root = frame.getRootPane();
        var group = baseline ? title(root) : strip(root);
        require(group != null, "missing lights at " + name);
        require(group.getBorder() == null, "test requires plain group");
        group.setBorder(new javax.swing.border.AbstractBorder() {
            boolean first = true;
            @Override public void paintBorder(Component c, Graphics g, int x, int y, int w, int h) {
                if (!first || group.isPaintingForPrint()) return;
                first = false;
                if (!baseline) check(root);
                log("first paint " + name + " observed=" + group.getBounds() + " title=" +
                    title(root).getBounds() + " content=" + frame.getContentPane().getBounds());
                EventQueue.invokeLater(after);
            }
        });
    }

    static void firstPaint() {
        var r = frame.getRootPane();
        JTextArea text = inside(frame.getContentPane(),JTextArea.class);
        require(text != null && text.getText().equals("initial"),"initial content");
        text.setText("edited buffer");
        text.select(7,13);
        var red = baseline ? null : light(r,"CLOSE");
        r.updateUI();
        require("buffer".equals(text.getSelectedText()),"title refresh changed selection");
        String before = selection(text);
        SwingUtilities.updateComponentTreeUI(frame);
        String rebuilt = selection(text);
        if (!baseline) {
            require(strip(r) != null && light(r,"CLOSE") != red,"UI refresh");
            red.doClick(0);
        }
        require(frame.isShowing(),"retired command closed editor");
        frame.applyComponentOrientation(ComponentOrientation.RIGHT_TO_LEFT);
        observe("recreated RTL", () -> {
            require(text == inside(frame.getContentPane(),JTextArea.class) &&
                "edited buffer".equals(text.getText()),"text or editor changed");
            String result = "titleOnly=" + before + " wholeTree=" + rebuilt + " mirrored=" + selection(text);
            log(result);
            try {
                if (baseline) Files.writeString(out.resolve("selection.txt"),result);
                else require(Files.readString(out.resolve("baseline/selection.txt")).equals(result),
                    "adapter changed selection relative to stock Metal");
            } catch (java.io.IOException ex) { throw new java.io.UncheckedIOException(ex); }
            action(KeyEvent.VK_A).doClick(0);
            require(saves == 1 && frame.isShowing(),"Apply");
            log("selection=" + text.getSelectedText() + " Apply=" + saves + " staleClose=0");
            (baseline ? original(title(r),"CloseAction") : light(r,"CLOSE")).doClick(0);
            require(!frame.isDisplayable(),"close did not run editor listener");
        });
    }

    static void opened(AWTEvent event) {
        if (!(event instanceof HierarchyEvent e) || (e.getChangeFlags() & HierarchyEvent.SHOWING_CHANGED) == 0 ||
            !(e.getComponent() instanceof JFrame f) || !f.isShowing()) return;
        frame = f;
        ++windows;
        var r = f.getRootPane();
        log("show decorated=" + decorated + " style=" + r.getWindowDecorationStyle() +
            " adapter=" + (strip(r)!=null) + " undecorated=" + f.isUndecorated());
        if (!decorated) {
            require(!f.isUndecorated() && strip(r) == null && r.getWindowDecorationStyle() == JRootPane.NONE,
                "default OS title changed");
            EventQueue.invokeLater(() -> action(KeyEvent.VK_C).doClick(0));
        } else {
            require(f.isUndecorated() && r.getWindowDecorationStyle() == JRootPane.FRAME,"not a client title");
            for (Component c : title(r).getComponents())
                if (c instanceof JButton b) require(b.isVisible() == baseline && b.isEnabled() == baseline,
                    "original on show");
            observe("installed", EditPadCheck::firstPaint);
        }
    }

    public static void main(String[] args) throws Exception {
        out = Path.of(args[0]);
        phase = "EditPad";
        Thread.setDefaultUncaughtExceptionHandler((t, error) -> fail(error));
        Class<?> provider = Class.forName("jdk.editpad.EditPadProvider");
        log("module=" + provider.getModule().getName() + " JDK=" + Runtime.version());
        Object editor = provider.getConstructor().newInstance();
        var edit = provider.getMethod("edit",String.class,String.class,Consumer.class,Consumer.class);
        Consumer<String> save = text -> {
            require(text.equals("edited buffer"),"unexpected saved text");
            ++saves;
        };
        Consumer<String> error = text -> { throw new AssertionError(text); };
        Toolkit.getDefaultToolkit().addAWTEventListener(EditPadCheck::opened, AWTEvent.HIERARCHY_EVENT_MASK);
        if (!baseline) {
            edit.invoke(editor, null, "initial", save, error);
            require(windows == 1 && saves == 0,"native Cancel");
        }
        EventQueue.invokeAndWait(() -> {
            decorated = true;
            JFrame.setDefaultLookAndFeelDecorated(true);
        });
        edit.invoke(editor, null, "initial", save, error);
        EventQueue.invokeAndWait(() -> require(windows == (baseline ? 1 : 2) && saves == 1 && !frame.isDisplayable(),"editor close"));
        log(baseline ? "PASS Metal unmodified EditPad" : "PASS Metal JDK EditPad native bypass, opt-in first paint, rebuild, input, Apply and Close");
        System.exit(0);
    }
}
