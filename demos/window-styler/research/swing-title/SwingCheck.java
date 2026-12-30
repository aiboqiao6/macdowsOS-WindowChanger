import java.awt.*;
import java.awt.event.*;
import java.awt.image.BufferedImage;
import java.io.*;
import java.nio.file.*;
import javax.imageio.ImageIO;
import javax.swing.*;
import javax.swing.plaf.basic.BasicInternalFrameUI;
import org.macdows.title.SwingTitle;
import org.macdows.title.WindowPressCheck;

public final class SwingCheck {
    private static Path output;
    private static int shown;
    private static final boolean observePaint = Boolean.getBoolean("wc.observePaint");
    private static final java.util.Set<JInternalFrame> mounted =
        java.util.Collections.newSetFromMap(new java.util.WeakHashMap<>());
    private static final java.util.Set<JInternalFrame> showing =
        java.util.Collections.newSetFromMap(new java.util.WeakHashMap<>());
    private static void require(boolean ok, String detail) {
        if (!ok) throw new AssertionError(detail);
    }
    static void log(String line) throws IOException {
        Files.writeString(output.resolve("result.log"), line + System.lineSeparator(),
            StandardOpenOption.CREATE, StandardOpenOption.APPEND);
    }
    static void fail(Throwable error) {
        try (var writer = new PrintWriter(output.resolve("error.log").toFile())) {
            error.printStackTrace(writer);
        } catch (Exception e) { e.printStackTrace(); }
        System.exit(1);
    }
    public static void premain(String path) {
        output = Path.of(path);
        Thread.setDefaultUncaughtExceptionHandler((t, e) -> fail(e));
        Toolkit.getDefaultToolkit().addAWTEventListener(event -> {
            if (event instanceof ContainerEvent add && add.getChild() instanceof JInternalFrame frame &&
                add.getContainer() instanceof JDesktopPane && add.getID() == ContainerEvent.COMPONENT_ADDED) {
                if (find(title(frame), "WindowChanger.Lights") != null) mounted.add(frame);
                else mounted.remove(frame);
            }
            if (event instanceof HierarchyEvent e && (e.getChangeFlags() & HierarchyEvent.SHOWING_CHANGED) != 0 &&
                e.getComponent() instanceof JInternalFrame frame) {
                if (!frame.isShowing()) showing.remove(frame);
                else if (frame.getParent() instanceof JDesktopPane) {
                    require(mounted.contains(frame) && find(title(frame),"WindowChanger.Lights") != null,
                        "first showing transition without lights");
                    for (var child : title(frame).getComponents())
                        if (child instanceof JButton && !isMenu(child))
                            require(!child.isVisible() && !child.isEnabled(),"original enabled at first showing");
                    if (showing.add(frame) && observePaint) new PaintCheck(frame);
                }
            }
            if (!observePaint && event instanceof ComponentEvent e && e.getID() == ComponentEvent.COMPONENT_SHOWN &&
                e.getComponent() instanceof JInternalFrame frame && frame.getParent() instanceof JDesktopPane) {
                EventQueue.invokeLater(() -> {
                    try { if (frame.isShowing()) check(frame); } catch (Throwable t) { fail(t); }
                });
            }
        }, AWTEvent.COMPONENT_EVENT_MASK | AWTEvent.CONTAINER_EVENT_MASK | AWTEvent.HIERARCHY_EVENT_MASK);
    }
    // Test-only border with no insets or drawing. Wait for natural Swing paints
    // instead of forcing layout or using printAll to decide when to advance.
    static final class PaintCheck extends javax.swing.border.AbstractBorder {
        static final boolean switchSkins = Boolean.getBoolean("wc.switchSkins");
        static final String[] skins = { "javax.swing.plaf.nimbus.NimbusLookAndFeel",
            "javax.swing.plaf.metal.MetalLookAndFeel", UIManager.getSystemLookAndFeelClassName() };
        static int skinIndex;
        final JInternalFrame frame;
        final JComponent pane;
        final Component strip;
        final JButton red;
        final javax.swing.border.Border original;
        int phase, paints, changes;
        boolean queued;

        PaintCheck(JInternalFrame frame) {
            this.frame = frame;
            pane = title(frame);
            strip = find(pane, "WindowChanger.Lights");
            red = light(frame, "CLOSE");
            original = pane.getBorder();
            var insets = pane.getInsets();
            pane.setBorder(BorderFactory.createCompoundBorder(original, this));
            require(insets.equals(pane.getInsets()), "observer changed insets");
            strip.addComponentListener(new ComponentAdapter() {
                public void componentMoved(ComponentEvent e) { ++changes; }
                public void componentResized(ComponentEvent e) { ++changes; }
            });
        }
        @Override public void paintBorder(Component c, Graphics g, int x, int y, int w, int h) {
            if (pane.isPaintingForPrint() || !frame.isShowing()) return;
            try {
                ++paints;
                require(strip == find(pane, "WindowChanger.Lights") && strip.isShowing() &&
                    strip.getX() == pane.getInsets().left && strip.getWidth() > 0 &&
                    light(frame, "CLOSE") == red && red.isShowing() && red.isEnabled() &&
                    red.getX() == 8 && red.getWidth() == 20 && red.getHeight() >= 12, "lost leading light at paint");
                for (var child : pane.getComponents()) {
                    if (isMenu(child)) require(child.isShowing() && child.isEnabled() &&
                        child.getX() >= strip.getX() + strip.getWidth(), "menu overlaps at paint");
                    else if (child instanceof JButton) require(!child.isEnabled() && !child.isVisible(),
                        "original active at paint");
                }
                require(red.getInsets().equals(new Insets(0, 3, 0, 3)) && strip.getY() >= 0 &&
                    strip.getY() + strip.getHeight() <= pane.getHeight(), "dialog border or clipped title after UI change");
                if (queued) return;
                queued = true;
                log("paint showing=" + (shown + 1) + " phase=" + phase + " number=" + paints +
                    " left=" + strip.getX() + " ltr=" + pane.getComponentOrientation().isLeftToRight() +
                    " pane=" + pane.getClass().getSimpleName() + " red=" + red.getBounds() +
                    " titleHeight=" + pane.getHeight() + " border=" + red.getBorder() +
                    " insets=" + red.getInsets() + " margin=" + red.getMargin() +
                    " buttonUI=" + red.getUI().getClass().getSimpleName());
                EventQueue.invokeLater(this::advance);
            } catch (Throwable t) { fail(t); }
        }
        // Deliver through the installed UI delegate, without moving the system pointer.
        void mouse(int id) {
            int modifiers = id == MouseEvent.MOUSE_PRESSED ? InputEvent.BUTTON1_DOWN_MASK : 0;
            red.dispatchEvent(new MouseEvent(red, id, System.currentTimeMillis(), modifiers,
                red.getWidth() / 2, red.getHeight() / 2, 1, false, MouseEvent.BUTTON1));
        }
        static long cpu() {
            return ProcessHandle.current().info().totalCpuDuration().orElseThrow().toMillis();
        }
        static boolean reused;
        void reuseDelegate() throws Exception {
            reused = true;
            pane.setBorder(original);
            var delegate = frame.getUI();
            var content = frame.getContentPane();
            int[] changes = {0};
            java.beans.PropertyChangeListener count = e -> ++changes[0];
            frame.addPropertyChangeListener("UI", count);
            mouse(MouseEvent.MOUSE_PRESSED);
            require(red.getModel().isPressed() && MetalRootCheck.gestureWatches() == 1, "no held red");
            frame.setUI(delegate);
            frame.removePropertyChangeListener("UI", count);
            var next = title(frame);
            require(frame.getUI() == delegate && next != pane && next.getParent() == frame &&
                content == frame.getContentPane(), "expected replacement title and same delegate");
            mouse(MouseEvent.MOUSE_RELEASED);
            red.doClick(0);
            log("same delegate UI events=" + changes[0] + " newPane=" + next.getClass().getSimpleName() +
                " oldStrip=" + (find(pane, "WindowChanger.Lights") != null) + " stale=" + !frame.isShowing() +
                " listeners=" + MetalRootCheck.gestureWatches());
            require(frame.isShowing() && !red.getModel().isPressed() && MetalRootCheck.gestureWatches() == 0,
                "old red closed replacement");
            var border = next.getBorder();
            next.setBorder(BorderFactory.createCompoundBorder(border, new javax.swing.border.AbstractBorder() {
                boolean seen;
                @Override public void paintBorder(Component component, Graphics g, int x, int y, int w, int h) {
                    if (seen || next.isPaintingForPrint()) return;
                    seen = true;
                    try {
                        var lamps = find(next, "WindowChanger.Lights");
                        log("first replacement paint left=" + (lamps == null ? "missing" : lamps.getX()) +
                            " oldStrip=" + (find(pane, "WindowChanger.Lights") != null));
                        require(lamps != null && lamps.isShowing() && lamps.getX() == next.getInsets().left &&
                            lamps.getWidth() > 0 && light(frame, "CLOSE") != red &&
                            find(pane, "WindowChanger.Lights") == null, "replacement first paint");
                        for (Component child : next.getComponents())
                            if (child instanceof JButton && !isMenu(child))
                                require(!child.isVisible() && !child.isEnabled(), "active replacement original");
                        EventQueue.invokeLater(() -> {
                            try {
                                next.setBorder(border);
                                require(content == frame.getContentPane(), "lost application content");
                                check(frame);
                            } catch (Throwable t) { fail(t); }
                        });
                    } catch (Throwable t) { fail(t); }
                }
            }));
            frame.revalidate();
            frame.repaint();
        }
        void advance() {
            try {
                require(pane.getComponentOrientation().isLeftToRight() == (phase != 1), "direction at paint");
                if (Boolean.getBoolean("wc.reuseDelegate")) {
                    if (!reused) reuseDelegate();
                    else finish();
                    return;
                }
                if (switchSkins) {
                    if (shown == 0 && skinIndex < skins.length) {
                        verify(frame, "look-" + skinIndex);
                        pane.setBorder(original);
                        mouse(MouseEvent.MOUSE_PRESSED);
                        require(red.getModel().isArmed() && red.getModel().isPressed() &&
                            MetalRootCheck.gestureWatches() == 1, "skin press not observed");
                        var host = SwingUtilities.getWindowAncestor(frame);
                        if (!WindowPressCheck.enabled()) SwingTitle.cancelWindowPress(host);
                        WindowPressCheck.expect(1);
                        host.setEnabled(false);
                        host.setEnabled(true);
                        mouse(MouseEvent.MOUSE_RELEASED);
                        require(frame.isShowing() && !red.getModel().isPressed() &&
                            MetalRootCheck.gestureWatches() == 0, "host disable leaked into skin switch");
                        WindowPressCheck.expect(0);
                        if (WindowPressCheck.enabled()) log("native owner disable round trip stale=0 observers=0");
                        log("owner handoff before skin=" + skinIndex + " visible=" + frame.isShowing() +
                            " listeners=" + MetalRootCheck.gestureWatches());
                        mouse(MouseEvent.MOUSE_PRESSED);
                        require(red.getModel().isArmed() && red.getModel().isPressed() &&
                            MetalRootCheck.gestureWatches() == 1, "missing new press before skin change");
                        WindowPressCheck.expect(1);
                        UIManager.setLookAndFeel(skins[skinIndex++]);
                        SwingUtilities.updateComponentTreeUI(frame);
                        require(title(frame) != pane && !red.isShowing(), "old title after skin change");
                        var next = light(frame, "CLOSE");
                        require(next != red && !red.getModel().isArmed() && !red.getModel().isPressed() &&
                            MetalRootCheck.gestureWatches() == 0, "retired press still active");
                        mouse(MouseEvent.MOUSE_RELEASED);
                        require(frame.isShowing() && next.isEnabled() && !next.getModel().isArmed() &&
                            !next.getModel().isPressed(), "old release reached replacement");
                        WindowPressCheck.expect(0);
                        log("skin interrupted=" + skinIndex + " oldPressed=" + red.getModel().isPressed() +
                            " newPressed=" + next.getModel().isPressed() + " listeners=" + MetalRootCheck.gestureWatches());
                        red.doClick(0);
                        require(frame.isShowing(), "old close survived skin change");
                        new PaintCheck(frame);
                    } else finish();
                    return;
                }
                if (shown == 0 && phase < 2) {
                    queued = false;
                    frame.applyComponentOrientation(++phase == 1 ? ComponentOrientation.RIGHT_TO_LEFT :
                        ComponentOrientation.LEFT_TO_RIGHT);
                    return;
                }
                if (shown == 0) {
                    long start = cpu();
                    int baseline = paints, layout = changes;
                    var idle = new Timer(1500, e -> {
                        try {
                            log("idle 1500ms titlePaints=" + (paints - baseline) + " stripChanges=" +
                                (changes - layout) + " processCpuMs=" + (cpu() - start));
                            finish();
                        } catch (Throwable t) { fail(t); }
                    });
                    idle.setRepeats(false);
                    idle.start();
                } else finish();
            } catch (Throwable t) { fail(t); }
        }
        void finish() throws Exception {
            pane.setBorder(original);
            check(frame);
        }
    }
    static JComponent title(JInternalFrame frame) {
        return ((BasicInternalFrameUI) frame.getUI()).getNorthPane();
    }
    static Component find(Container pane, String name) {
        for (Component child : pane.getComponents()) if (name.equals(child.getName())) return child;
        return null;
    }
    static JButton light(JInternalFrame frame, String name) {
        var strip = (Container)find(title(frame), "WindowChanger.Lights");
        return (JButton)find(strip, "WindowChanger." + name);
    }
    static boolean isMenu(Component child) {
        return child instanceof JLabel || child instanceof JMenuBar ||
            "InternalFrameTitlePane.menuButton".equals(child.getName());
    }
    static void verify(JInternalFrame frame, String name) throws Exception {
        frame.validate();
        JComponent pane = title(frame);
        var strip = (Container)find(pane, "WindowChanger.Lights");
        log(name + " " + pane.getClass().getName() + " layout=" + pane.getLayout().getClass().getName() +
            " strip=" + (strip == null ? "missing" : strip.getBounds()) + " title=" + pane.getSize() +
            " frameLTR=" + frame.getComponentOrientation().isLeftToRight() +
            " paneLTR=" + pane.getComponentOrientation().isLeftToRight());
        int originals = 0;
        Component menu = null;
        for (Component child : pane.getComponents()) {
            if (isMenu(child)) {
                require(menu == null && child.isShowing() && child.isEnabled() && child.getWidth() > 0, "menu lost");
                menu = child;
                log("menu " + menu.getClass().getName() + " " + menu.getBounds());
            } else if (child instanceof JButton button) {
                log("button " + button.getToolTipText() + " " + button.getBounds() +
                    " visible=" + button.isVisible() + " enabled=" + button.isEnabled());
                require(!button.isVisible() && !button.isEnabled(), "unsuppressed");
                originals++;
            }
        }
        if (pane instanceof javax.swing.plaf.metal.MetalInternalFrameTitlePane)
            require(menu == null, "unexpected Metal menu");
        else require(menu != null && strip != null && menu.getX() >= strip.getX() + strip.getWidth(), "menu overlaps lights");
        require(strip != null && strip.isShowing() && strip.getX() == pane.getInsets().left &&
            strip.getWidth() > 0 && strip.getHeight() > 0 && originals > 0, "left layout");
        require(light(frame, "CLOSE").isShowing(), "missing close");
        var image = new BufferedImage(pane.getWidth(), pane.getHeight(), BufferedImage.TYPE_INT_RGB);
        var g = image.createGraphics();
        // Nimbus paints the background on the enclosing internal frame.
        // Render that parent as well to preserve real title contrast.
        g.translate(-pane.getX(), -pane.getY());
        frame.printAll(g);
        g.dispose();
        ImageIO.write(image, "png", output.resolve(name + ".png").toFile());
    }
    private static void inspectorModal(JFrame window, JInternalFrame frame) throws Exception {
        var red = light(frame, "CLOSE");
        int[] counts = {0, 0};
        javax.accessibility.AccessibleAction cached = red.getAccessibleContext().getAccessibleAction();
        String[] scope = {null};
        var observer = new javax.swing.event.InternalFrameAdapter() {
            @Override public void internalFrameClosing(javax.swing.event.InternalFrameEvent e) { ++counts[1]; }
        };
        frame.addInternalFrameListener(observer);
        AWTEventListener confirm = event -> {
            if (event.getID() != WindowEvent.WINDOW_OPENED || !(event.getSource() instanceof JDialog d) ||
                    d.getOwner() != window || !d.isModal() || !"Title check".equals(d.getTitle())) return;
            var ok = d.getRootPane().getDefaultButton();
            require(ok != null && ok.isEnabled() && ok.isShowing(), "inspector OK");
            if (counts[0] == 1) {
                require(d.isShowing() && !red.getModel().isPressed(), "inspector input state");
                require(cached.doAccessibleAction(0), "cached action unavailable");
                scope[0] = d.getModalityType() + " ownerEnabled=" + window.isEnabled();
                require(counts[1] == 0 && frame.isShowing() && red == light(frame, "CLOSE") &&
                    !red.getModel().isPressed() && !red.getModel().isArmed() && MetalRootCheck.gestureWatches() == 0 &&
                    ok.isShowing() && ok.isEnabled(), "blocked inspector command");
            }
            ++counts[0];
            ok.doClick(0);
        };
        var message = Class.forName("sun.tools.jconsole.inspector.ThreadDialog")
            .getConstructor(Component.class, Object.class, String.class, int.class)
            .newInstance(window, "Local title check", "Title check", JOptionPane.INFORMATION_MESSAGE);
        Toolkit.getDefaultToolkit().addAWTEventListener(confirm, AWTEvent.WINDOW_EVENT_MASK);
        try {
            MetalRootCheck.hold(red);
            ((Runnable) message).run();
            boolean cancelled = !red.getModel().isArmed() && !red.getModel().isPressed();
            MetalRootCheck.complete(red);
            log("inspector OK=" + counts[0] + " cancelled=" + cancelled + " stale close=" + counts[1] +
                " same red=" + (frame.isShowing() && red == light(frame, "CLOSE")) +
                " gesture listeners=" + MetalRootCheck.gestureWatches());
            require(cancelled && counts[0] == 1 && counts[1] == 0 && frame.isShowing() &&
                red == light(frame, "CLOSE"), "inspector stale action");
            // Open a separate prompt with no pending press. An old accessible
            // reference can still request a new click during its modal loop.
            ((Runnable) message).run();
            require(counts[0] == 2 && scope[0] != null && counts[1] == 0 && frame.isShowing() &&
                red == light(frame, "CLOSE") && red.isShowing() && MetalRootCheck.gestureWatches() == 0, "inspector second prompt");
            log("inspector access " + scope[0] + " close=" + counts[1] + " OK=" + counts[0] +
                " listeners=" + MetalRootCheck.gestureWatches());
        } finally {
            Toolkit.getDefaultToolkit().removeAWTEventListener(confirm);
            frame.removeInternalFrameListener(observer);
        }
    }

    static void check(JInternalFrame frame) throws Exception {
        if (++shown > 2) return;
        require(mounted.contains(frame) && showing.contains(frame), "missed desktop insertion or first showing");
        log("Observed original suppression at window showing " + shown);
        if ("javax.swing.plaf.metal.MetalLookAndFeel".equals(System.getProperty("swing.defaultlaf")))
            require(title(frame) instanceof javax.swing.plaf.metal.MetalInternalFrameTitlePane, "not Metal");
        verify(frame, "installed-" + shown);
        JFrame window = (JFrame)SwingUtilities.getWindowAncestor(frame);
        if (shown == 1) {
            if (Boolean.getBoolean("wc.inspectModal")) inspectorModal(window, frame);
            light(frame, "CLOSE").doClick(0);
            require(!frame.isShowing(), "close");
            log("original close hid child");
            EventQueue.invokeLater(() -> {
                var bar = window.getJMenuBar();
                var key = KeyStroke.getKeyStroke(KeyEvent.VK_N, InputEvent.CTRL_DOWN_MASK);
                for (int i=0; i<bar.getMenuCount(); ++i) {
                    JMenu menu = bar.getMenu(i);
                    if (menu == null) continue;
                    for (int j=0; j<menu.getItemCount(); ++j) {
                        var item = menu.getItem(j);
                        if (item != null && key.equals(item.getAccelerator()) && item.isEnabled()) {
                            item.doClick(0);
                            return;
                        }
                    }
                }
                fail(new AssertionError("reopen action"));
            });
        } else {
            var pane = title(frame);
            var icon = find((Container)find(pane,"WindowChanger.Lights"), "WindowChanger.FrameIcon");
            SwingTitle.stop();
            restored(frame);
            if (pane instanceof javax.swing.plaf.metal.MetalInternalFrameTitlePane) {
                require(title(frame) == pane && frame.getFrameIcon() == (icon == null ? null : ((JLabel)icon).getIcon()),
                    "Metal frame icon or pane identity changed on detach");
                log("Restored original title and application icon");
            }
            log("PASS installed Swing internal window");
            System.exit(0);
        }
    }
    static void restored(JInternalFrame frame) {
        frame.validate();
        require(find(title(frame), "WindowChanger.Lights") == null, "strip still present");
        String layout = title(frame).getLayout().getClass().getName();
        require(layout.endsWith("$WindowsTitlePaneLayout") || layout.endsWith("$SynthTitlePaneLayout") ||
            layout.endsWith("BasicInternalFrameTitlePane$Handler") || layout.endsWith("$MetalTitlePaneLayout"), "layout " + layout);
        for (Component child : title(frame).getComponents())
            if (child instanceof JButton && !isMenu(child)) require(child.isVisible() && child.isEnabled(), "restore");
    }
    static void metal() throws Exception {
        JFrame root = new JFrame("Metal title check");
        JDesktopPane desktop = new JDesktopPane();
        root.setContentPane(desktop);
        root.setSize(760, 520);
        JInternalFrame palette = new JInternalFrame("Tools", true, true, true, true);
        palette.putClientProperty("JInternalFrame.isPalette", Boolean.TRUE);
        palette.setDefaultCloseOperation(WindowConstants.DO_NOTHING_ON_CLOSE);
        var original = title(palette);
        var before = original.getLayout();
        var height = original.getPreferredSize().height;
        var input = new JTextField("preserved");
        palette.add(input);
        palette.setSize(440, 250);
        var closed = new int[1];
        palette.addInternalFrameListener(new javax.swing.event.InternalFrameAdapter() {
            @Override public void internalFrameClosing(javax.swing.event.InternalFrameEvent event) { ++closed[0]; }
        });
        try (SwingTitle binding = SwingTitle.install(desktop)) {
            desktop.add(palette);
            require(find(original, "WindowChanger.Lights") != null, "palette not mounted before show " +
                before.getClass().getName() + " controls " + original.getComponentCount());
            palette.setVisible(true);
            root.setVisible(true);
            verify(palette, "palette");
            require(title(palette) == original && original.getHeight() == height, "original palette and height");
            require(light(palette, "MAXIMIZE") == null && light(palette, "MINIMIZE") == null, "extra palette actions");
            light(palette, "CLOSE").doClick(0);
            require(closed[0] == 1 && palette.isShowing(), "cancel close once");
            palette.applyComponentOrientation(ComponentOrientation.RIGHT_TO_LEFT);
            verify(palette, "palette-rtl");
            palette.putClientProperty("JInternalFrame.isPalette", Boolean.FALSE);
            verify(palette, "metal-document-rtl");
            require(original == title(palette) && original.getLayout() != before, "same Metal title pane");
            palette.setTitle("");
            palette.setFrameIcon(null);
            verify(palette, "plain-rtl");
            light(palette, "MAXIMIZE").doClick(0);
            require(palette.isMaximum(), "maximize");
            light(palette, "MAXIMIZE").doClick(0);
            require(!palette.isMaximum(), "restore");
            palette.setTitle("New document");
            palette.applyComponentOrientation(ComponentOrientation.LEFT_TO_RIGHT);
            verify(palette, "metal-text");
            require(palette.getFrameIcon().getIconHeight() == 0, "do not create a double-close target without an icon");
            var first = find(original, "WindowChanger.Lights");
            palette.setTitle("Updated title");
            require(first == find(original,"WindowChanger.Lights"), "title refresh must keep the lights");
            palette.setTitle("");
            require(palette.getFrameIcon() == null && first == find(original, "WindowChanger.Lights"),
                "empty title releases only the reservation");
            var picture = UIManager.getIcon("InternalFrame.icon");
            palette.setFrameIcon(picture);
            verify(palette,"metal-icon");
            palette.setTitle("Document with an unsaved change");
            verify(palette,"metal-document");
            var strip = (JPanel)find(original, "WindowChanger.Lights");
            require(first == strip, "new icon must keep the lights");
            var iconView = (JLabel)find(strip, "WindowChanger.FrameIcon");
            require(iconView != null && iconView.getIcon() == picture && iconView.isShowing() &&
                iconView.getX() >= light(palette,"MAXIMIZE").getBounds().getMaxX() &&
                palette.getFrameIcon().getIconWidth() == strip.getPreferredSize().width, "icon in the leading group");
            var point = SwingUtilities.convertPoint(iconView,iconView.getWidth()/2,iconView.getHeight()/2,original);
            original.dispatchEvent(new MouseEvent(original, MouseEvent.MOUSE_CLICKED, System.currentTimeMillis(),
                0,point.x,point.y,2,false,MouseEvent.BUTTON1));
            require(closed[0] == 2 && palette.isShowing(), "Metal icon double-click close veto");
            light(palette, "MINIMIZE").doClick(0);
            require(palette.isIcon() && palette.getFrameIcon() == picture, "iconify restores native icon");
            boolean desktopPicture = false;
            for (var item : palette.getDesktopIcon().getComponents())
                if (item instanceof JButton button && button.getIcon() == picture) desktopPicture = true;
            require(desktopPicture, "desktop icon retains original image");
            palette.setIcon(false);
            verify(palette, "metal-deiconified");
            palette.setTitle("A long document title that should be shortened before the lights without overlapping them");
            palette.applyComponentOrientation(ComponentOrientation.RIGHT_TO_LEFT);
            require(palette.getFrameIcon() == picture, "native RTL icon");
            verify(palette,"metal-long-rtl");
            for (var item : original.getComponents())
                if (item instanceof JButton)
                    require(item.getX() > find(original,"WindowChanger.Lights").getWidth(),
                        "RTL title needs a layout gap before the controls");
            palette.applyComponentOrientation(ComponentOrientation.LEFT_TO_RIGHT);
            var changed = UIManager.getIcon("Tree.closedIcon");
            palette.setFrameIcon(changed);
            palette.setMaximizable(false);
            verify(palette,"metal-long-ltr");
            var current = (JPanel)find(original, "WindowChanger.Lights");
            require(((JLabel)find(current,"WindowChanger.FrameIcon")).getIcon() == changed &&
                palette.getFrameIcon().getIconWidth() == current.getWidth(), "new icon and capability update");
            palette.setMaximizable(true);
            log("PASS Metal title update, icon double-click, desktop iconify, restore, new icon and long title");
            palette.putClientProperty("JInternalFrame.isPalette", Boolean.TRUE);
            palette.applyComponentOrientation(ComponentOrientation.LEFT_TO_RIGHT);
            verify(palette, "palette-return");
            require(palette.getFrameIcon() == changed, "palette switch releases latest icon");
            palette.updateUI();
            verify(palette, "palette-rebuilt");
            require(input.getText().equals("preserved"), "editor lost");
            JInternalFrame tools = new JInternalFrame("Close only", false, true, false, false);
            tools.setSize(220,160);
            desktop.add(tools);
            tools.putClientProperty("JInternalFrame.frameType", "palette");
            tools.setVisible(true);
            verify(tools, "palette-close-only");
            require(light(tools, "MAXIMIZE") == null && light(tools, "MINIMIZE") == null, "close only");
            tools.putClientProperty("JInternalFrame.frameType", "normal");
            verify(tools,"metal-close-only");
            tools.putClientProperty("JInternalFrame.frameType", "palette");
            light(tools, "CLOSE").doClick(0);
            require(tools.isClosed() && tools.getParent() == null, "close only dispatch");
            log("PASS Metal close-only frameType, normal, reopen and original close");
        } finally {
            root.dispose();
        }
        restored(palette);
        log("PASS Metal original palette, RTL, close veto, empty frame, ordinary title restoration, rebuild, detach");
    }
    static void roleChanges() throws Exception {
        var root = new JFrame("Swing title capabilities");
        var desktop = new JDesktopPane();
        root.setContentPane(desktop);
        root.setSize(680, 450);
        root.setVisible(true);
        try {
            for (String look : new String[]{UIManager.getSystemLookAndFeelClassName(),
                                            "javax.swing.plaf.metal.MetalLookAndFeel"}) {
                UIManager.setLookAndFeel(look);
                var frame = new JInternalFrame("Commands", true, true, true, false);
                var input = new JTextField("stay");
                frame.add(input);
                frame.setSize(480, 260);
                desktop.add(frame);
                frame.setVisible(true);
                var pane = title(frame);
                JButton close = null;
                for (var item : pane.getComponents()) {
                    if (item instanceof JButton button && button.getActionListeners().length == 1 &&
                        button.getActionListeners()[0] instanceof javax.swing.plaf.basic.BasicInternalFrameTitlePane.CloseAction)
                        close = button;
                }
                require(close != null, "original close");
                int[] events = new int[3];
                try (SwingTitle binding = SwingTitle.install(desktop)) {
                    var group = find(pane, "WindowChanger.Lights");
                    var red = light(frame, "CLOSE");
                    require(group != null && red != null, "mounted");
                    close.addPropertyChangeListener("enabled", e -> {
                        if (Boolean.TRUE.equals(e.getNewValue())) ++events[0];
                    });
                    pane.addContainerListener(new ContainerAdapter() {
                        public void componentRemoved(ContainerEvent e) {
                            if (e.getChild() == group) ++events[1];
                        }
                    });
                    red.addHierarchyListener(e -> {
                        if ((e.getChangeFlags() & HierarchyEvent.PARENT_CHANGED) != 0 && red.getParent() == null)
                            ++events[2];
                    });
                    input.select(1, 3);
                    frame.setIconifiable(true);
                    var yellow = light(frame, "MINIMIZE");
                    require(yellow != null && yellow.isShowing(), "new minimum");
                    frame.applyComponentOrientation(ComponentOrientation.RIGHT_TO_LEFT);
                    frame.setMaximizable(false);
                    require(light(frame, "MAXIMIZE") == null, "old maximum");
                    frame.setIconifiable(false);
                    frame.setMaximizable(true);
                    frame.applyComponentOrientation(ComponentOrientation.LEFT_TO_RIGHT);
                    log(look + " closeReenabled=" + events[0] + " stripRemoved=" + events[1] +
                        " redRemoved=" + events[2]);
                    require(events[0] == 0 && events[1] == 0 && events[2] == 0 &&
                        group == find(pane, "WindowChanger.Lights") && red == light(frame, "CLOSE"), "retained controls");
                    require(!close.isEnabled() && !close.isVisible(), "old close");
                    yellow.doClick(0);
                    require(!frame.isIcon(), "retired minimize");
                    verify(frame, "roles-" + pane.getClass().getSimpleName());
                    light(frame, "MAXIMIZE").doClick(0);
                    require(frame.isMaximum(), "new maximum");
                    light(frame, "MAXIMIZE").doClick(0);
                    require(!frame.isMaximum() && "ta".equals(input.getSelectedText()), "restore, selection");
                    frame.setDefaultCloseOperation(WindowConstants.DO_NOTHING_ON_CLOSE);
                    int[] calls = {0};
                    frame.addInternalFrameListener(new javax.swing.event.InternalFrameAdapter() {
                        public void internalFrameClosing(javax.swing.event.InternalFrameEvent event) { ++calls[0]; }
                    });
                    red.doClick(0);
                    require(calls[0] == 1 && !frame.isClosed(), "original close cancellation");
                    var lights = (Container)group;
                    red.getModel().setArmed(true);
                    red.getModel().setPressed(true);
                    lights.setComponentZOrder(red, lights.getComponentCount() - 1);
                    red.getModel().setPressed(false);
                    log(look + " reordered release count=" + (calls[0] - 1));
                    require(calls[0] == 1, "close delivered after reorder");
                    verify(frame, "order-" + pane.getClass().getSimpleName());
                    var replacement = light(frame, "CLOSE");
                    red.doClick(0);
                    require(replacement != red && calls[0] == 1, "old close survived reorder");
                    lights.removeAll();
                    verify(frame, "refill-" + pane.getClass().getSimpleName());
                    replacement.doClick(0);
                    require(calls[0] == 1 && events[0] == 0 && events[1] == 0, "original exposure or stale close");
                    require("ta".equals(input.getSelectedText()), "selection changed after refill");
                    light(frame, "CLOSE").doClick(0);
                    require(calls[0] == 2, "replacement did not deliver once");
                    log(look + " after refill stale=0 sourceEnabled=0 stripRemoved=0 current=1");
                }
                restored(frame);
                require(events[0] == 1 && events[1] == 1, "single rollback");
                frame.dispose();
            }
        } finally { root.dispose(); }
        log("PASS capabilities, original buttons, retained strip, stale command, veto and rollback");
    }
    static void pendingTitle() throws Exception {
        var root = new JFrame("Swing pending title");
        var desktop = new JDesktopPane();
        var frame = new JInternalFrame("Edit", true, true, true, true);
        var input = new JTextField("editor");
        frame.add(input);
        frame.setUI(new BasicInternalFrameUI(frame));
        frame.setSize(460, 250);
        desktop.add(frame);
        root.setContentPane(desktop);
        root.setSize(660, 400);
        root.setVisible(true);
        frame.setVisible(true);
        try {
            input.select(1, 4);
            var ui = frame.getUI();
            var layoutType = title(frame).getLayout().getClass();
            try (var binding = SwingTitle.install(desktop)) {
                frame.setUI(ui);
                var skipped = title(frame);
                frame.setUI(ui);
                require(title(frame) != skipped && skipped.getLayout().getClass() == layoutType &&
                        find(skipped, "WindowChanger.Lights") == null, "retired pending layout");
                frame.applyComponentOrientation(ComponentOrientation.RIGHT_TO_LEFT);
                frame.validate();
                verify(frame, "same-delegate-rtl");
                require("dit".equals(input.getSelectedText()), "selection lost on pending replacement");
                light(frame, "MAXIMIZE").doClick(0);
                require(frame.isMaximum(), "replacement maximize");
                light(frame, "MAXIMIZE").doClick(0);
                require(!frame.isMaximum(), "replacement restore");
                log("same delegate consecutive rebuild RTL selection and zoom preserved");
                frame.setUI(ui);
            }
            require(title(frame).getLayout().getClass() == layoutType, "waiting layout retained after detach");
            restored(frame);
            var foreign = new FlowLayout();
            try (var binding = SwingTitle.install(desktop)) {
                frame.setUI(ui);
                title(frame).setLayout(foreign);
                frame.validate();
                require(find(title(frame), "WindowChanger.Lights") == null, "foreign layout taken over");
            }
            require(title(frame).getLayout() == foreign, "foreign layout overwritten");
            log("PASS handoff, pending detach and foreign layout preserved");
        } finally { root.dispose(); }
    }
    static void handoff() throws Exception {
        UIManager.setLookAndFeel(UIManager.getSystemLookAndFeelClassName());
        var root = new JFrame("Swing action transfer");
        var desktop = new JDesktopPane();
        root.setContentPane(desktop);
        root.setSize(640, 420);
        root.setVisible(true);
        try {
            var frame = new JInternalFrame("Document", true, true, true, true);
            frame.setDefaultCloseOperation(WindowConstants.DO_NOTHING_ON_CLOSE);
            int[] calls = {0, 0};
            frame.addInternalFrameListener(new javax.swing.event.InternalFrameAdapter() {
                public void internalFrameClosing(javax.swing.event.InternalFrameEvent event) { ++calls[0]; }
            });
            desktop.add(frame);
            frame.setSize(450, 260);
            frame.setVisible(true);
            var pane = title(frame);
            var close = java.util.Arrays.stream(pane.getComponents()).filter(c -> c instanceof JButton)
                .map(c -> (JButton)c).filter(b -> b.getActionListeners().length == 1 &&
                    b.getActionListeners()[0] instanceof javax.swing.plaf.basic.BasicInternalFrameTitlePane.CloseAction)
                .findFirst().orElseThrow();
            try (var binding = SwingTitle.install(desktop)) {
                var red = light(frame, "CLOSE");
                close.setEnabled(true);
                require(!close.isEnabled() && !close.getModel().isEnabled() && !close.isVisible(),
                    "component refresh re-enabled original");
                close.getModel().setEnabled(true);
                require(!close.isEnabled() && !close.getModel().isEnabled() && red.isEnabled(),
                    "model refresh re-enabled original");
                log("internal source and model refresh stayed disabled");
                var old = close.getActionListeners()[0];
                var model = red.getModel();
                model.setArmed(true);
                model.setPressed(true);
                close.removeActionListener(old);
                close.addActionListener(e -> ++calls[1]);
                model.setPressed(false);
                model.setArmed(false);
                log("release old=" + calls[0] + " replacement=" + calls[1] +
                    " originalVisible=" + close.isVisible() + " enabled=" + close.isEnabled());
                require(calls[0] == 0 && calls[1] == 0, "release after listener exchange");
                require(close.isShowing() && close.isEnabled() && red.getParent() != pane &&
                    find(pane, "WindowChanger.Lights") == null, "restore foreign listener");
                close.doClick(0);
                require(calls[1] == 1, "replacement delivered once");
                SwingUtilities.updateComponentTreeUI(frame);
                var next = light(frame, "CLOSE");
                require(next != null && next != red, "new UI delegation");
                red.doClick(0);
                next.doClick(0);
                require(calls[0] == 1 && calls[1] == 1, "only current UI can close");
            }
            restored(frame);
            log("PASS handoff, release, original listener fallback, UI rebuild and detach");
        } finally { root.dispose(); }
    }
    public static void main(String[] args) throws Exception {
        output = Path.of(args[0]);
        if (args.length > 1 && "pending".equals(args[1])) {
            SwingUtilities.invokeAndWait(() -> { try { pendingTitle(); } catch (Throwable error) { fail(error); } });
            System.exit(0);
        }
        if (args.length > 1 && "handoff".equals(args[1])) {
            SwingUtilities.invokeAndWait(() -> { try { handoff(); } catch (Throwable error) { fail(error); } });
            System.exit(0);
        }
        if (args.length > 1 && "roles".equals(args[1])) {
            SwingUtilities.invokeAndWait(() -> { try { roleChanges(); } catch (Throwable error) { fail(error); } });
            System.exit(0);
        }
        if (args.length > 1 && "metal".equals(args[1])) {
            UIManager.setLookAndFeel("javax.swing.plaf.metal.MetalLookAndFeel");
            SwingUtilities.invokeAndWait(() -> { try { metal(); } catch (Throwable error) { fail(error); } });
            System.exit(0);
        }
        UIManager.setLookAndFeel(UIManager.getSystemLookAndFeelClassName());
        SwingUtilities.invokeAndWait(() -> {
            try {
                JFrame root = new JFrame("Swing title check");
                JDesktopPane desktop = new JDesktopPane();
                root.setContentPane(desktop);
                root.setSize(740, 510);
                JInternalFrame frame = new JInternalFrame("Internal window with editable content", true, true, true, true);
                JTextField input = new JTextField("preserved");
                frame.add(input);
                frame.setSize(460, 300);
                desktop.add(frame);
                frame.setVisible(true);
                root.setVisible(true);
                try (SwingTitle binding = SwingTitle.install(desktop)) {
                    verify(frame, "all");
                    light(frame, "MAXIMIZE").doClick(0);
                    require(frame.isMaximum(), "maximize");
                    light(frame, "MAXIMIZE").doClick(0);
                    require(!frame.isMaximum(), "restore");
                    light(frame, "MINIMIZE").doClick(0);
                    require(frame.isIcon(), "iconify");
                    frame.setIcon(false);
                    frame.applyComponentOrientation(ComponentOrientation.RIGHT_TO_LEFT);
                    verify(frame, "rtl");
                    frame.setClosable(false);
                    require(light(frame, "MINIMIZE").isVisible() && (light(frame, "CLOSE") == null ||
                        !light(frame, "CLOSE").isVisible()), "removed close");
                    frame.setClosable(true);
                    frame.setMaximizable(false);
                    require(light(frame, "MAXIMIZE") == null || !light(frame, "MAXIMIZE").isShowing(), "capability");
                    frame.setMaximizable(true);
                    var windows = UIManager.getSystemLookAndFeelClassName();
                    frame.setUI(new BasicInternalFrameUI(frame));
                    verify(frame, "basic");
                    var bar = (JMenuBar) java.util.Arrays.stream(title(frame).getComponents())
                        .filter(JMenuBar.class::isInstance).findFirst().orElseThrow();
                    bar.getMenu(0).doClick(0);
                    require(bar.getMenu(0).isPopupMenuVisible(), "basic menu activation");
                    MenuSelectionManager.defaultManager().clearSelectedPath();
                    UIManager.setLookAndFeel("javax.swing.plaf.nimbus.NimbusLookAndFeel");
                    SwingUtilities.updateComponentTreeUI(frame);
                    verify(frame, "nimbus");
                    frame.applyComponentOrientation(ComponentOrientation.LEFT_TO_RIGHT);
                    Component menu = find(title(frame), "InternalFrameTitlePane.menuButton");
                    menu.dispatchEvent(new MouseEvent(menu, MouseEvent.MOUSE_PRESSED, System.currentTimeMillis(),
                        InputEvent.BUTTON1_DOWN_MASK, 1, 1, 1, false, MouseEvent.BUTTON1));
                    var path = MenuSelectionManager.defaultManager().getSelectedPath();
                    boolean popup = false;
                    for (MenuElement item : path) {
                        if (item instanceof JPopupMenu p && p.getInvoker() == frame && p.isShowing() &&
                            p.getComponentCount() > 0) popup = true;
                    }
                    require(popup, "nimbus system menu activation, selection path=" + path.length);
                    log("PASS original Basic and Nimbus system menus");
                    menu.dispatchEvent(new MouseEvent(menu, MouseEvent.MOUSE_RELEASED, System.currentTimeMillis(),
                        0, 1, 1, 1, false, MouseEvent.BUTTON1));
                    MenuSelectionManager.defaultManager().clearSelectedPath();
                    light(frame, "MAXIMIZE").doClick(0);
                    require(frame.isMaximum(), "nimbus maximize");
                    light(frame, "MAXIMIZE").doClick(0);
                    require(!frame.isMaximum(), "nimbus restore");
                    frame.applyComponentOrientation(ComponentOrientation.RIGHT_TO_LEFT);
                    verify(frame, "nimbus-rtl");
                    UIManager.setLookAndFeel(UIManager.getCrossPlatformLookAndFeelClassName());
                    SwingUtilities.updateComponentTreeUI(frame);
                    verify(frame,"metal-from-nimbus");
                    frame.setComponentOrientation(ComponentOrientation.LEFT_TO_RIGHT);
                    title(frame).setComponentOrientation(ComponentOrientation.RIGHT_TO_LEFT);
                    verify(frame,"metal-independent-pane");
                    var latest = new ImageIcon(new BufferedImage(16,16,BufferedImage.TYPE_INT_RGB));
                    frame.setFrameIcon(latest);
                    UIManager.setLookAndFeel(windows);
                    SwingUtilities.updateComponentTreeUI(frame);
                    frame.setComponentOrientation(ComponentOrientation.RIGHT_TO_LEFT);
                    verify(frame, "windows-default-pane");
                    frame.applyComponentOrientation(ComponentOrientation.LEFT_TO_RIGHT);
                    verify(frame, "rebuilt");
                    require(frame.getFrameIcon() == latest, "custom icon on return to Windows");
                    log("PASS mixed frame and pane directions after UI replacement, latest application icon");
                    require(input.getText().equals("preserved"), "input changed");
                    JComponent pane = title(frame);
                    JButton help = new JButton("Help");
                    pane.add(help);
                    require(find(pane, "WindowChanger.Lights") == null && help.isEnabled(), "ambiguous");
                    pane.remove(help);
                    require(find(pane, "WindowChanger.Lights") != null, "recovery");
                }
                restored(frame);
                root.dispose();
                log("PASS capabilities, commands, input, unknown child, theme, mirror, detach");
            } catch (Throwable e) { fail(e); }
        });
        System.exit(0);
    }
}
