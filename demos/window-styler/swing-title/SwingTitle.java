package org.macdows.title;

import java.awt.*;
import java.awt.event.*;
import java.beans.PropertyChangeListener;
import java.util.Collections;
import java.util.EnumMap;
import java.util.Set;
import java.util.WeakHashMap;
import static javax.swing.GroupLayout.PREFERRED_SIZE;
import javax.swing.*;
import javax.swing.plaf.basic.BasicInternalFrameTitlePane;
import javax.swing.plaf.basic.BasicInternalFrameUI;
import javax.swing.plaf.metal.MetalInternalFrameTitlePane;

/** Opt-in integration for Swing windows with native title controls. No bytecode changes. */
public final class SwingTitle implements AutoCloseable {
    private static final String WINDOWS = "com.sun.java.swing.plaf.windows.WindowsInternalFrameTitlePane";
    private static final String SYNTH = "javax.swing.plaf.synth.SynthInternalFrameTitlePane";
    private static final String BASIC = BasicInternalFrameTitlePane.class.getName();
    private static final String METAL = MetalInternalFrameTitlePane.class.getName();
    private static final Object OWNER = new Object();

    private static boolean supports(JComponent title) {
        String type = title.getClass().getName();
        if (title.getLayout() == null) return false;
        String layout = title.getLayout().getClass().getName();
        // These JDK painters delimit the text with the menu component and
        // the caption group. Metal paints the icon at the edge independently.
        return (type.equals(WINDOWS) && layout.equals(WINDOWS + "$WindowsTitlePaneLayout")) ||
               (type.equals(SYNTH) && layout.equals(SYNTH + "$SynthTitlePaneLayout")) ||
               (type.equals(METAL) && layout.equals(METAL + "$MetalTitlePaneLayout")) ||
               (type.equals(BASIC) && layout.equals(BASIC + "$Handler"));
    }

    private static boolean systemMenu(JComponent title, Component candidate) {
        String type = title.getClass().getName();
        if (type.equals(WINDOWS)) return candidate instanceof JLabel;
        if (type.equals(BASIC) && candidate instanceof JMenuBar) {
            JMenuBar bar = (JMenuBar) candidate;
            return bar.getMenuCount() == 1 && bar.getMenu(0) != null &&
                candidate.getClass().getName().equals(BASIC + "$SystemMenuBar");
        }
        if (!type.equals(SYNTH) || !(candidate instanceof JButton)) return false;
        JButton button = (JButton) candidate;
        return "InternalFrameTitlePane.menuButton".equals(button.getName()) &&
            button.getActionListeners().length == 0 && button.getMouseListeners().length > 0;
    }
    private static SwingTitle startup;
    // A disposed top-level window may retain an entire desktop hierarchy.
    // The frame's client property owns the binding, never the global observer.
    private final Set<Binding> bindings = Collections.newSetFromMap(new WeakHashMap<>());
    private final Set<MetalRootTitle> roots = Collections.newSetFromMap(new WeakHashMap<>());
    private final JDesktopPane scope;
    private final AWTEventListener events = this::changed;
    private void changed(AWTEvent event) {
        if (!(event instanceof ContainerEvent) || !EventQueue.isDispatchThread()) return;
        ContainerEvent change = (ContainerEvent) event;
        if (scope == null && change.getChild() instanceof JRootPane &&
            (change.getContainer() instanceof JFrame || change.getContainer() instanceof JDialog)) {
            JRootPane root = (JRootPane) change.getChild();
            if (change.getID() == ContainerEvent.COMPONENT_ADDED) {
                if (root.getClientProperty(OWNER) != null) return;
                MetalRootTitle title = new MetalRootTitle(root, (Window) change.getContainer());
                roots.add(title);
                root.putClientProperty(OWNER, title);
                title.start();
            } else if (roots.remove(root.getClientProperty(OWNER))) {
                ((MetalRootTitle) root.getClientProperty(OWNER)).close();
                root.putClientProperty(OWNER, null);
            }
            return;
        }
        if (!(change.getContainer() instanceof JDesktopPane) ||
            !(change.getChild() instanceof JInternalFrame)) return;
        JInternalFrame frame = (JInternalFrame) change.getChild();
        if (scope != null && change.getContainer() != scope) return;
        if (change.getID() == ContainerEvent.COMPONENT_ADDED) attach(frame);
        else if (bindings.remove(frame.getClientProperty(OWNER))) ((Binding) frame.getClientProperty(OWNER)).detach();
    }

    // Standard JVM launch option. Does not scan processes or register a transformer.
    public static void premain(String options) {
        // The Toolkit loads AWT, a prerequisite of JAWT on the Java 8 JRE.
        if (startup == null) startup = new SwingTitle(null);
        // A Windows bundle declares its companion's digest in this JAR.
        // Plain JARs and the explicit java-only mode keep the pure Java path.
        if (options == null || options.isEmpty()) {
            WindowPress.enable();
        } else if ("native-frame".equals(options) && WindowPress.enable()) {
            startup.enableSystemFrames();
        } else if ("window-press".equals(options) && !WindowPress.enable()) {
            System.err.println("SwingTitle: native notifications unavailable. Using Java events only.");
        }
    }

    /** Call before a host disables and re-enables an AWT window in one EDT
     * callback. Window.enabled is not a bound Swing property. Only existing
     * press listeners in this exact window are relevant, including documents.
     */
    public static void cancelWindowPress(Window window) {
        checkThread();
        java.util.Objects.requireNonNull(window);
        for (AWTEventListener listener : Toolkit.getDefaultToolkit().getAWTEventListeners(AWTEvent.WINDOW_STATE_EVENT_MASK)) {
            if (listener instanceof AWTEventListenerProxy) listener = ((AWTEventListenerProxy) listener).getListener();
            if (listener instanceof Light && ((Light) listener).pressedWindow == window)
                ((Light) listener).cancelPress();
        }
    }

    public static void stop() {
        checkThread();
        if (startup != null) startup.close();
        startup = null;
    }

    private SwingTitle(JDesktopPane scope) {
        this.scope = scope;
        Toolkit.getDefaultToolkit().addAWTEventListener(events, AWTEvent.CONTAINER_EVENT_MASK);
    }

    private AWTEventListener shown;
    private void enableSystemFrames() {
        if (shown != null) return;
        shown = event -> {
            if (event.getID() != ComponentEvent.COMPONENT_SHOWN || !(event.getSource() instanceof Window)) return;
            Window window = (Window) event.getSource();
            if (EventQueue.isDispatchThread()) systemFrame(window, true);
        };
        Toolkit.getDefaultToolkit().addAWTEventListener(shown, AWTEvent.COMPONENT_EVENT_MASK);
    }

    /** Opt-in, local Windows system captions only. Owned by the native peer
     * until explicit release or peer destruction. Must be called on the EDT. */
    public static boolean systemFrame(Window window, boolean install) {
        checkThread();
        if (window == null || !window.isDisplayable() || (install && !window.isShowing())) return false;
        if (window instanceof Frame) {
            if (((Frame) window).isUndecorated()) return false;
        } else if (window instanceof Dialog) {
            if (((Dialog) window).isUndecorated()) return false;
        } else return false;
        return WindowPress.frame(window, install);
    }

    public static SwingTitle install(JDesktopPane desktop) {
        checkThread();
        SwingTitle owner = new SwingTitle(java.util.Objects.requireNonNull(desktop));
        for (JInternalFrame frame : desktop.getAllFrames())
            if (frame.getParent() == desktop) owner.attach(frame);
        return owner;
    }

    private static void checkThread() {
        if (!EventQueue.isDispatchThread()) throw new IllegalStateException("Swing EDT required");
    }

    private void attach(JInternalFrame frame) {
        if (frame.getClientProperty(OWNER) != null) return;
        Binding binding = new Binding(frame);
        bindings.add(binding);
        frame.putClientProperty(OWNER, binding);
        binding.refresh();
    }

    @Override public void close() {
        checkThread();
        Toolkit.getDefaultToolkit().removeAWTEventListener(events);
        if (shown != null) {
            Toolkit.getDefaultToolkit().removeAWTEventListener(shown);
            shown = null;
        }
        for (Binding binding : new java.util.ArrayList<>(bindings)) binding.detach();
        bindings.clear();
        for (MetalRootTitle title : new java.util.ArrayList<>(roots)) {
            title.close();
            title.root.putClientProperty(OWNER, null);
        }
        roots.clear();
    }

    enum Kind {
        CLOSE(0xff5f57), MINIMIZE(0xffbd2e), MAXIMIZE(0x28c840);
        final Color color;
        Kind(int rgb) { color = new Color(rgb); }
        boolean offered(JInternalFrame frame) {
            switch (this) {
                case CLOSE: return frame.isClosable();
                case MINIMIZE: return frame.isIconifiable();
                case MAXIMIZE: return frame.isMaximizable();
                default: throw new AssertionError(this);
            }
        }
        static Kind of(Action action) {
            if (action instanceof BasicInternalFrameTitlePane.CloseAction) return CLOSE;
            if (action instanceof BasicInternalFrameTitlePane.IconifyAction) return MINIMIZE;
            if (action instanceof BasicInternalFrameTitlePane.MaximizeAction) return MAXIMIZE;
            return null;
        }
    }

    private static Window document(Window w) {
        while (w.getOwner() != null) w = w.getOwner();
        return w;
    }

    private static boolean inScope(Window target, Dialog dialog) {
        if (!dialog.isModal()) return false;
        for (Window w = target; w != null; w = w.getOwner())
            if (w == dialog) return false;
        boolean documentModal = dialog.getModalityType() == Dialog.ModalityType.DOCUMENT_MODAL;
        if (documentModal) {
            if (document(dialog) != document(target)) return false;
            for (Window w = dialog.getOwner(); w != null; w = w.getOwner())
                if (w == target) return true;
        }
        for (Window w = target; w != null; w = w.getOwner()) {
            Dialog.ModalExclusionType exclusion = w.getModalExclusionType();
            if (exclusion == Dialog.ModalExclusionType.TOOLKIT_EXCLUDE ||
                (exclusion == Dialog.ModalExclusionType.APPLICATION_EXCLUDE &&
                 dialog.getModalityType() != Dialog.ModalityType.TOOLKIT_MODAL)) return false;
        }
        return true;
    }

    private static long shownOrder(Dialog dialog) {
        if (!(dialog instanceof JDialog)) return 0;
        JRootPane root = ((JDialog) dialog).getRootPane();
        Object title = root == null ? null : root.getClientProperty(OWNER);
        return title instanceof MetalRootTitle ? ((MetalRootTitle) title).shownOrder : 0;
    }

    private static boolean blocks(Window target, Dialog dialog) {
        if (!inScope(target, dialog)) return false;
        // Two modal dialogs can be in each other's scope. AWT gives the
        // stronger one priority, then the one shown later (not created later).
        // Its owned windows also remain usable. Never guess an unknown order.
        for (Window w = target; w != null; w = w.getOwner()) {
            if (!(w instanceof Dialog) || !w.isShowing()) continue;
            Dialog ancestor = (Dialog) w;
            if (!inScope(dialog, ancestor)) continue;
            int priority = ancestor.getModalityType().compareTo(dialog.getModalityType());
            if (priority > 0) return false;
            if (priority == 0 && shownOrder(dialog) != 0 && shownOrder(ancestor) > shownOrder(dialog))
                return false;
        }
        return true;
    }

    // AWT can leave a modal-blocked owner enabled. Accessible actions and
    // doClick bypass native input filtering, including for a dialog that was
    // already visible before the press. Only inspect windows on actual input.
    static boolean acceptsInput(Window target) {
        if (target == null || !target.isEnabled()) return false;
        for (Window w : Window.getWindows()) {
            if (w instanceof Dialog && w.isShowing() && blocks(target, (Dialog) w)) return false;
        }
        return true;
    }

    private static final class Light extends JButton implements AWTEventListener {
        private Window pressedWindow;
        private long peerPress;
        private Window owner;
        private final WindowAdapter activation = new WindowAdapter() {
            @Override public void windowActivated(WindowEvent event) { repaint(); }
            @Override public void windowDeactivated(WindowEvent event) { cancelPress(); repaint(); }
        };
        @Override public void addNotify() {
            super.addNotify();
            owner = SwingUtilities.getWindowAncestor(this);
            if (owner != null) owner.addWindowListener(activation);
        }
        @Override public void removeNotify() {
            if (owner != null) owner.removeWindowListener(activation);
            owner = null;
            super.removeNotify();
        }
        Light() {
            super();
            setRolloverEnabled(true);
            addChangeListener(e -> {
                if (!getModel().isPressed()) {
                    unwatch();
                } else if (pressedWindow == null && isShowing()) {
                    pressedWindow = SwingUtilities.getWindowAncestor(this);
                    // A document-modal dialog can open and close on a nested
                    // event loop without ever activating the owner. Reused
                    // dialogs get COMPONENT_SHOWN but no second WINDOW_OPENED.
                    if (pressedWindow != null) {
                        JInternalFrame doc = (JInternalFrame) SwingUtilities.getAncestorOfClass(JInternalFrame.class, this);
                        if (!acceptsInput(pressedWindow) || (doc != null && !doc.isEnabled())) {
                            cancelPress();
                            return;
                        }
                        peerPress = WindowPress.watch(pressedWindow);
                        Toolkit.getDefaultToolkit().addAWTEventListener(this, AWTEvent.COMPONENT_EVENT_MASK |
                            AWTEvent.WINDOW_EVENT_MASK | AWTEvent.WINDOW_STATE_EVENT_MASK);
                    }
                }
            });
            addHierarchyListener(e -> {
                if (pressedWindow != null && (!isShowing() || SwingUtilities.getWindowAncestor(this) != pressedWindow))
                    cancelPress();
            });
        }

        // BoxLayout owns the slot. A skin may change title height, never the pitch.
        @Override public Dimension getPreferredSize() { return new Dimension(20, 16); }
        @Override public Dimension getMinimumSize() { return new Dimension(20, 0); }
        @Override public Dimension getMaximumSize() { return new Dimension(20, Short.MAX_VALUE); }
        @Override protected void paintComponent(Graphics graphics) {
            Graphics2D g = (Graphics2D) graphics.create();
            try {
                int d = Math.min(12, Math.min(getWidth(), getHeight()));
                if (d < 1) return;
                g.setRenderingHint(RenderingHints.KEY_ANTIALIASING, RenderingHints.VALUE_ANTIALIAS_ON);
                boolean down = getModel().isArmed() && getModel().isPressed();
                Color color = !isEnabled() ? new Color(0x969696) :
                    owner != null && !owner.isActive() ? new Color(0xb5b5b5) : getForeground();
                g.setColor(down ? color.darker() : color);
                g.fillOval((getWidth() - d) / 2, (getHeight() - d) / 2, d, d);
                if (isEnabled() && (down || getModel().isRollover())) {
                    g.translate(getWidth() * .5, getHeight() * .5);
                    g.scale(d / 12., d / 12.);
                    g.setColor(new Color(0x4c3f31));
                    g.setStroke(new BasicStroke(1.35f, BasicStroke.CAP_ROUND, BasicStroke.JOIN_ROUND));
                    if (Kind.CLOSE.color.equals(getForeground())) g.rotate(Math.PI / 4);
                    g.drawLine(-3, 0, 3, 0);
                    if (!Kind.MINIMIZE.color.equals(getForeground())) g.drawLine(0, -3, 0, 3);
                }
            } finally {
                g.dispose();
            }
        }

        @Override public void setModel(ButtonModel model) {
            if (pressedWindow != null && model != getModel()) cancelPress();
            super.setModel(model);
        }

        private boolean finishPeerPress() {
            long ticket = peerPress;
            peerPress = 0;
            return ticket == 0 || WindowPress.finish(ticket);
        }

        // DefaultButtonModel dispatches the action before its release change
        // event. A disable/enable pair on the peer invalidates only this press.
        @Override protected void fireActionPerformed(ActionEvent event) {
            if (finishPeerPress()) super.fireActionPerformed(event);
        }

        private void unwatch() {
            finishPeerPress();
            if (pressedWindow == null) return;
            pressedWindow = null;
            Toolkit.getDefaultToolkit().removeAWTEventListener(this);
        }

        void cancelPress() {
            ButtonModel m = getModel();
            m.setArmed(false);
            m.setPressed(false);
            unwatch();
        }

        @Override public void eventDispatched(AWTEvent e) {
            if (pressedWindow == null || !EventQueue.isDispatchThread()) return;
            int id = e.getID();
            if (e.getSource() == pressedWindow && (id == WindowEvent.WINDOW_DEACTIVATED ||
                    id == WindowEvent.WINDOW_STATE_CHANGED || id == WindowEvent.WINDOW_ICONIFIED ||
                    id == ComponentEvent.COMPONENT_HIDDEN)) cancelPress();
            else if (id == ComponentEvent.COMPONENT_SHOWN && e.getSource() instanceof Dialog &&
                     blocks(pressedWindow, (Dialog) e.getSource())) cancelPress();
        }

        @Override public void updateUI() {
            super.updateUI();
            // WindowsButtonUI can reinstall its full dialog-button border
            // when updateComponentTreeUI reaches a newly mounted title.
            setBorder(BorderFactory.createEmptyBorder(0, 3, 0, 3));
        }
    }

    static final class Control implements javax.swing.event.ChangeListener {
        final Kind kind;
        final JButton source;
        final Action command;
        JButton light;
        final boolean enabled;
        final boolean visible;
        private ButtonModel locked;

        // AbstractButton updates the component first and its model second.
        // Suppress re-enabling from the model before Swing mirrors its state.
        // Doing this inside the component property notification can recurse.
        void lock() {
            locked = source.getModel();
            locked.addChangeListener(this);
        }

        void unlock() {
            if (locked != null) locked.removeChangeListener(this);
            locked = null;
        }

        @Override public void stateChanged(javax.swing.event.ChangeEvent e) {
            if (locked != null && locked == source.getModel() && locked.isEnabled())
                locked.setEnabled(false);
        }

        Control(Kind kind, JButton source, Action command) {
            this.kind = kind;
            this.source = source;
            this.command = command;
            enabled = source.isEnabled();
            visible = source.isVisible();
            newLight();
        }

        void cancelPress() { ((Light) light).cancelPress(); }

        void newLight() {
            light = new Light();
            light.setName("WindowChanger." + kind);
            light.setFocusable(false);
            light.setOpaque(false);
            light.setContentAreaFilled(false);
            light.setForeground(kind.color);
            light.getAccessibleContext().setAccessibleName(source.getAccessibleContext().getAccessibleName());
        }
    }

    // Both JDK title families use the same physical left-to-right order.
    // Same-parent setComponentZOrder skips ContainerEvent, so guard it too.
    static final class Lights extends JPanel {
        final BoxLayout cells = new BoxLayout(this, BoxLayout.X_AXIS);
        Runnable changed;
        boolean retired;

        Lights() {
            setName("WindowChanger.Lights");
            // BoxLayout.X_AXIS keeps this edge physical in RTL as well.
            setBorder(BorderFactory.createEmptyBorder(0, 8, 0, 0));
            setLayout(cells);
            enableEvents(AWTEvent.CONTAINER_EVENT_MASK);
        }

        @Override protected void processContainerEvent(ContainerEvent event) {
            super.processContainerEvent(event);
            if (changed != null) changed.run();
        }

        @Override public void setComponentZOrder(Component child, int index) {
            int previous = getComponentZOrder(child);
            super.setComponentZOrder(child, index);
            if (previous != index && changed != null) changed.run();
        }

        boolean ordered(EnumMap<Kind, Control> controls, boolean palette, JLabel picture) {
            int count = palette ? 1 : controls.size();
            if (retired || getLayout() != cells || getComponentCount() != count + (picture == null ? 0 : 1))
                return false;
            int index = 0;
            for (Control c : controls.values()) {
                if (palette && c.kind != Kind.CLOSE) continue;
                if (getComponent(index++) != c.light) return false;
            }
            return picture == null || picture == getComponent(index);
        }

        void retire(JComponent host) {
            if (retired) return;
            retired = true;
            host.revalidate();
            host.repaint();
        }

        // Keep all original button models locked. Old lights lose their
        // listeners, including when a delayed doClick arrives after layout.
        boolean renew(EnumMap<Kind, Control> controls, boolean palette, JLabel picture, ActionListener target) {
            retired = true;
            for (Control c : controls.values()) {
                if (palette && c.kind != Kind.CLOSE) continue;
                JButton old = c.light;
                old.removeActionListener(target);
                old.getModel().setArmed(false);
                old.setEnabled(false);
                if (old.getParent() == this) remove(old);
            }
            if (picture != null && picture.getParent() == this) remove(picture);
            if (getComponentCount() != 0 || (picture != null && picture.getParent() != null)) return false;
            if (getLayout() != cells) setLayout(cells);
            for (Control c : controls.values()) {
                if (palette && c.kind != Kind.CLOSE) continue;
                c.newLight();
                c.light.addActionListener(target);
                add(c.light);
            }
            if (picture != null) add(picture);
            retired = false;
            return ordered(controls, palette, picture);
        }
    }

    // Metal draws its caption after frameIcon. Let the painter reserve the
    // preferred width of the real leading group, which also displays the
    // application's icon. No title text, painting offsets or frame bounds
    // are changed. Keep the reservation independent of the component tree.
    private static class MetalSlot implements Icon {
        final Icon original;
        final int width;

        MetalSlot(Icon original, Dimension preferred) {
            this.original = original;
            width = preferred.width;
        }
        @Override public int getIconWidth() { return width; }
        @Override public int getIconHeight() { return original == null ? 0 : original.getIconHeight(); }
        @Override public void paintIcon(Component c, Graphics g, int x, int y) {
            // Metal already has a real icon component inside the title.
            // A non-title consumer can still display the original icon.
            if (!(c instanceof JInternalFrame) && original != null) original.paintIcon(c, g, x, y);
        }
    }

    // Default icons must still participate in LookAndFeel replacement.
    private static final class MetalDefaultSlot extends MetalSlot implements javax.swing.plaf.UIResource {
        MetalDefaultSlot(Icon icon, Dimension size) { super(icon, size); }
    }

    private static final class Binding implements ActionListener {
        final JInternalFrame frame;
        final EnumMap<Kind, Control> controls = new EnumMap<>(Kind.class);
        JComponent pane;
        Lights strip;
        JComponent menu;
        JLabel picture;
        LayoutManager previous;
        GroupLayout layout;
        boolean updating, palette;
        JButton metalClose;
        MetalSlot slot;
        final PropertyChangeListener changes = event -> {
            switch (event.getPropertyName()) {
                case "UI": refresh(); break;
                case "componentOrientation":
                    // applyComponentOrientation also notifies every old button.
                    if (event.getSource() instanceof JInternalFrame || event.getSource() == pane) reflow(null);
                    break;
                case "closable": case "iconable": case "maximizable":
                    // The JDK adds/removes the actual button in its own listener.
                    // It may run either before or after this property notification.
                    if (strip == null) refresh();
                    else sync();
                    break;
                case "JInternalFrame.isPalette": case "JInternalFrame.frameType":
                    if (pane instanceof MetalInternalFrameTitlePane) refresh();
                    break;
                case "frameIcon":
                    if (!updating && pane instanceof MetalInternalFrameTitlePane && !palette)
                        iconChanged();
                    break;
                case "title":
                    // Ordinary title edits only need the JDK's own repaint.
                    if (pane instanceof MetalInternalFrameTitlePane && !palette && strip != null &&
                        captionLeftToRight() &&
                        (slot != null) != needsMetalSlot(slot == null ? null : slot.original))
                        reflow(null);
                    break;
                case "enabled":
                    if (event.getSource() == pane) {
                        if (!pane.isEnabled()) controls.values().forEach(Control::cancelPress);
                        sync();
                        break;
                    }
                    // A disabled document also invalidates a held gesture.
                case "selected":
                    if (event.getSource() instanceof JInternalFrame && Boolean.FALSE.equals(event.getNewValue()))
                        controls.values().forEach(Control::cancelPress);
                    break;
                case "maximum":
                case "icon":
                    if (event.getSource() instanceof JInternalFrame) controls.values().forEach(Control::cancelPress);
                    if (event.getSource() == metalClose) refresh();
                    else sync();
                    break;
                case "ToolTipText": sync(); break;
                case "model":
                    if (!updating && event.getSource() instanceof JButton) {
                        updating = true;
                        try { release(); }
                        finally { updating = false; }
                    }
                    break;
            }
        };
        final ComponentAdapter visibility = new ComponentAdapter() {
            @Override public void componentShown(ComponentEvent e) { suppress(); }
        };
        final ContainerAdapter children = new ContainerAdapter() {
            @Override public void componentAdded(ContainerEvent e) { reflow(e); }
            @Override public void componentRemoved(ContainerEvent e) { reflow(e); }
        };

        // Reinstalling the same UI instance replaces its title without an
        // "UI" property change. During COMPONENT_ADDED BasicInternalFrameUI
        // has not assigned northPane yet. Check it at the first real layout.
        BasicInternalFrameUI retiredUI;
        FirstLayout pending;
        final ContainerAdapter titles = new ContainerAdapter() {
            @Override public void componentRemoved(ContainerEvent event) {
                if (pending != null && event.getChild() == pending.title) pending.restore();
                if (updating || event.getChild() != pane) return;
                retiredUI = frame.getUI() instanceof BasicInternalFrameUI ?
                    (BasicInternalFrameUI) frame.getUI() : null;
                updating = true;
                try { release(); }
                finally { updating = false; }
            }

            @Override public void componentAdded(ContainerEvent event) {
                if (updating || pending != null || retiredUI == null || retiredUI != frame.getUI() ||
                    !(event.getChild() instanceof BasicInternalFrameTitlePane)) return;
                JComponent title = (JComponent) event.getChild();
                if (!supports(title)) return;
                pending = new FirstLayout(title);
                title.setLayout(pending);
            }
        };

        final class FirstLayout implements LayoutManager {
            final JComponent title;
            final LayoutManager original;

            FirstLayout(JComponent title) {
                this.title = title;
                original = title.getLayout();
            }

            void restore() {
                if (pending == this) pending = null;
                if (title.getLayout() == this) title.setLayout(original);
            }

            @Override public void layoutContainer(Container parent) {
                if (pending != this || parent != title || title.getLayout() != this) return;
                restore();
                if (frame.getClientProperty(OWNER) == Binding.this && title.getParent() == frame &&
                    retiredUI != null && frame.getUI() == retiredUI && retiredUI.getNorthPane() == title)
                    refresh();
                LayoutManager current = title.getLayout();
                if (current != null && current != this) current.layoutContainer(parent);
            }
            @Override public Dimension preferredLayoutSize(Container c) { return original.preferredLayoutSize(c); }
            @Override public Dimension minimumLayoutSize(Container c) { return original.minimumLayoutSize(c); }
            @Override public void addLayoutComponent(String name, Component c) { original.addLayoutComponent(name, c); }
            @Override public void removeLayoutComponent(Component c) { original.removeLayoutComponent(c); }
        }

        Binding(JInternalFrame frame) {
            this.frame = frame;
            frame.addPropertyChangeListener(changes);
            frame.addContainerListener(titles);
        }

        void iconChanged() {
            if (frame.getFrameIcon() == slot) return;
            // The application has already replaced the reservation. Never
            // write the old icon back over the new value.
            slot = null;
            JLabel old = picture;
            picture = null;
            if (old != null) strip.remove(old);
            if (frame.getFrameIcon() instanceof MetalSlot) refresh();
            else reflow(null);
        }

        @Override public void actionPerformed(ActionEvent event) {
            if (updating || pane == null || strip == null || strip.getParent() != pane ||
                pane.getLayout() != layout || pane.getParent() != frame ||
                !(frame.getUI() instanceof BasicInternalFrameUI) || ((BasicInternalFrameUI) frame.getUI()).getNorthPane() != pane) return;
            Window owner = SwingUtilities.getWindowAncestor(frame);
            if (!pane.isEnabled() || !frame.isEnabled() || !acceptsInput(owner)) return;
            if (!strip.ordered(controls, palette, picture)) { strip.retire(pane); return; }
            for (Control c : controls.values()) {
                if (event.getSource() != c.light) continue;
                if (!c.kind.offered(frame) || !c.light.isEnabled() || !c.light.isShowing() ||
                    c.light.getParent() != strip || c.source.getParent() != pane) return;
                // add/removeActionListener has no property notification. A host can
                // change the listener between press and release without a layout.
                ActionListener[] listeners = c.source.getActionListeners();
                if (listeners.length != 1 || listeners[0] != c.command) {
                    updating = true;
                    try { release(); }
                    finally { updating = false; }
                    return;
                }
                if (c.source.isVisible() || c.source.isEnabled()) {
                    suppress();
                    return;
                }
                c.command.actionPerformed(new ActionEvent(c.source, ActionEvent.ACTION_PERFORMED,
                    c.source.getActionCommand(), event.getWhen(), event.getModifiers()));
                return;
            }
        }

        void watch(Control c) {
            c.lock();
            c.light.addActionListener(this);
            c.source.addComponentListener(visibility);
            c.source.addPropertyChangeListener(changes);
        }

        void restore(Control c) {
            c.unlock();
            c.light.removeActionListener(this);
            c.source.removeComponentListener(visibility);
            c.source.removePropertyChangeListener(changes);
            c.source.setEnabled(c.enabled);
            c.source.setVisible(c.visible);
        }

        // Only reconcile an exact JDK capability change. An unrelated child,
        // a layout replacement or a different UI delegate needs full discovery.
        boolean updateRole(ContainerEvent event) {
            if (!(event.getChild() instanceof JButton) || event.getChild() == menu) return false;
            JButton button = (JButton) event.getChild();
            ActionListener[] actions = button.getActionListeners();
            if (actions.length != 1 || !(actions[0] instanceof Action)) return false;
            Action action = (Action) actions[0];
            Kind kind = Kind.of(action);
            boolean adding = event.getID() == ContainerEvent.COMPONENT_ADDED;
            // Basic adds all buttons initially, even unavailable ones. Enabling
            // a capability can remove and reinsert that same button in one call.
            if (kind == null || (adding && !kind.offered(frame))) return false;
            Control current = controls.get(kind);
            if (adding) {
                if (current != null || button.getParent() != pane) return false;
                Control next = new Control(kind, button, action);
                controls.put(kind, next);
                int index = 0;
                for (Kind other : controls.keySet()) {
                    if (other == kind) break;
                    ++index;
                }
                strip.add(next.light, index);
                watch(next);
                if (kind == Kind.CLOSE && pane instanceof MetalInternalFrameTitlePane) {
                    metalClose = button;
                    button.addPropertyChangeListener("icon", changes);
                }
            } else {
                if (current == null || current.source != button || controls.size() == 1) return false;
                if (controls.keySet().stream().noneMatch(other -> other != kind && other.offered(frame)))
                    return false;
                if (button == metalClose) {
                    button.removePropertyChangeListener("icon", changes);
                    metalClose = null;
                }
                controls.remove(kind);
                strip.remove(current.light);
                restore(current);
            }
            return true;
        }

        void reflow(ContainerEvent event) {
            if (updating) return;
            if (strip != null && strip.getParent() == pane && pane.getParent() == frame &&
                pane.getLayout() == layout && (!palette || event == null) &&
                frame.getUI() instanceof BasicInternalFrameUI && ((BasicInternalFrameUI) frame.getUI()).getNorthPane() == pane &&
                (slot == null || frame.getFrameIcon() == slot)) {
                updating = true;
                try {
                    if (event == null || updateRole(event)) {
                        arrange();
                        return;
                    }
                } finally { updating = false; }
            }
            refresh();
        }

        void refresh() {
            if (updating) return;
            if (pending != null) pending.restore();
            retiredUI = null;
            updating = true;
            try {
                release();
                if (!(frame.getUI() instanceof BasicInternalFrameUI)) return;
                JComponent title = ((BasicInternalFrameUI) frame.getUI()).getNorthPane();
                if (title == null || title.getParent() != frame || !supports(title)) return;
                pane = title;
                pane.addContainerListener(children);
                pane.addPropertyChangeListener("componentOrientation", changes);
                pane.addPropertyChangeListener("enabled", changes);
                boolean metal = pane instanceof MetalInternalFrameTitlePane;
                if (metal) {
                    for (Component item : pane.getComponents()) {
                        if (!(item instanceof JButton)) return;
                        JButton button = (JButton) item;
                        ActionListener[] actions = button.getActionListeners();
                        if (actions.length == 1 && actions[0] instanceof BasicInternalFrameTitlePane.CloseAction) {
                            metalClose = button;
                            button.addPropertyChangeListener("icon", changes);
                            break;
                        }
                    }
                    // The UI delegate switches the actual close icon when it
                    // processes either palette property. Listener order can
                    // change after updateUI(), so check its applied state.
                    palette = metalClose != null && metalClose.getIcon() != null &&
                        metalClose.getIcon() == UIManager.getIcon("InternalFrame.paletteCloseIcon") &&
                        metalClose.getIcon() != UIManager.getIcon("InternalFrame.closeIcon") &&
                        (Boolean.TRUE.equals(frame.getClientProperty("JInternalFrame.isPalette")) ||
                         "palette".equals(frame.getClientProperty("JInternalFrame.frameType")));
                    if (frame.getFrameIcon() instanceof MetalSlot) return;
                }
                JComponent menu = null;
                for (Component item : pane.getComponents()) {
                    if (systemMenu(title, item)) {
                        if (menu != null || !item.isVisible()) return;
                        menu = (JComponent)item;
                        continue;
                    }
                    if (!(item instanceof JButton)) return;
                    JButton button = (JButton) item;
                    ActionListener[] listeners = button.getActionListeners();
                    if (listeners.length != 1 || !(listeners[0] instanceof Action)) return;
                    Action command = (Action) listeners[0];
                    Kind kind = Kind.of(command);
                    if (kind == null || controls.containsKey(kind)) return;
                    controls.put(kind, new Control(kind, button, command));
                }
                if (palette) {
                    Control close = controls.get(Kind.CLOSE);
                    if (!frame.isClosable() || close == null || !close.visible) return;
                } else {
                    if ((!metal && menu == null) || (!frame.isClosable() && !frame.isMaximizable() &&
                        !frame.isIconifiable())) return;
                    for (Kind kind : Kind.values())
                        if (kind.offered(frame) && !controls.containsKey(kind)) return;
                }
                mount(menu);
            } finally {
                updating = false;
            }
        }

        boolean captionLeftToRight() { return frame.getComponentOrientation().isLeftToRight(); }

        boolean needsMetalSlot(Icon original) {
            String text = frame.getTitle();
            return original != null || (text != null && !text.isEmpty());
        }

        void mount(JComponent menu) {
            previous = pane.getLayout();
            this.menu = menu;
            strip = new Lights();
            strip.setOpaque(false);
            strip.setComponentOrientation(ComponentOrientation.LEFT_TO_RIGHT);
            strip.changed = () -> {
                if (!updating && !strip.ordered(controls, palette, picture)) strip.retire(pane);
            };
            for (Control control : controls.values()) {
                if (palette && control.kind != Kind.CLOSE) continue;
                strip.add(control.light);
            }
            for (Control c : controls.values()) watch(c);
            arrange();
        }

        void arrange() {
            int nativeHeight = menu == null ? previous.preferredLayoutSize(pane).height : 0;
            sync();
            boolean ltr = pane.getComponentOrientation().isLeftToRight();
            // In RTL Metal already paints from the right. The collapsed
            // caption controls delimit text at the left of the usable area.
            boolean document = pane instanceof MetalInternalFrameTitlePane && !palette;
            boolean rtlText = document && !captionLeftToRight();
            if (slot != null && (rtlText || !needsMetalSlot(slot.original))) {
                if (picture != null) strip.remove(picture);
                picture = null;
                frame.setFrameIcon(slot.original);
                slot = null;
            }
            if (document && !rtlText) {
                Icon icon = slot == null ? frame.getFrameIcon() : slot.original;
                if (needsMetalSlot(icon)) {
                    if (icon != null && picture == null) {
                        picture = new JLabel(icon);
                        picture.setName("WindowChanger.FrameIcon");
                        picture.setAlignmentY(Component.CENTER_ALIGNMENT);
                        strip.add(picture);
                    }
                    Dimension size = strip.getPreferredSize();
                    if (slot == null || slot.width != size.width)
                        slot = icon instanceof javax.swing.plaf.UIResource ?
                            new MetalDefaultSlot(icon, size) : new MetalSlot(icon, size);
                }
            }
            layout = new GroupLayout(pane) {
                @Override public void layoutContainer(Container parent) {
                    if (layout != this || parent != pane) return;
                    if (!updating && !strip.ordered(controls, palette, picture)) {
                        updating = true;
                        try {
                            if (!strip.renew(controls, palette, picture, Binding.this)) { release(); return; }
                            sync();
                            invalidateLayout(parent);
                        } finally { updating = false; }
                    }
                    super.layoutContainer(parent);
                }
            };
            pane.setLayout(layout);
            // GroupLayout mirrors its sequence with the pane. The original
            // title painter uses the system menu and the collapsed control
            // group to delimit its text, so both remain in the same title.
            // All four JDK painters follow the frame. GroupLayout follows the
            // pane, which may still have the default direction after updateUI.
            // Reverse only the native caption sequence when the two differ.
            boolean sameDirection = ltr == captionLeftToRight();
            GroupLayout.SequentialGroup horizontal = layout.createSequentialGroup();
            GroupLayout.ParallelGroup vertical = layout.createParallelGroup(GroupLayout.Alignment.CENTER);
            if (ltr) horizontal.addComponent(strip, PREFERRED_SIZE, PREFERRED_SIZE, PREFERRED_SIZE);
            if (menu != null) {
                if (sameDirection)
                    horizontal.addComponent(menu, PREFERRED_SIZE, PREFERRED_SIZE, PREFERRED_SIZE);
                vertical.addComponent(menu, PREFERRED_SIZE, PREFERRED_SIZE, PREFERRED_SIZE);
                vertical.addComponent(strip, PREFERRED_SIZE, PREFERRED_SIZE, PREFERRED_SIZE);
            } else {
                // Keep Metal's existing title height, including compact palettes.
                vertical.addComponent(strip, nativeHeight, nativeHeight, nativeHeight);
            }
            // The collapsed original controls form the other text boundary.
            JButton boundary = controls.values().iterator().next().source;
            if (sameDirection) horizontal.addGap(0, 0, Short.MAX_VALUE);
            if (ltr && rtlText)
                horizontal.addPreferredGap(strip, boundary, LayoutStyle.ComponentPlacement.UNRELATED);
            for (Control c : controls.values()) {
                horizontal.addComponent(c.source, 0, 0, 0);
                vertical.addComponent(c.source, 0, 0, 0);
            }
            if (!ltr && rtlText)
                horizontal.addPreferredGap(boundary, strip, LayoutStyle.ComponentPlacement.UNRELATED);
            if (!sameDirection) {
                horizontal.addGap(0, 0, Short.MAX_VALUE);
                if (menu != null)
                    horizontal.addComponent(menu, PREFERRED_SIZE, PREFERRED_SIZE, PREFERRED_SIZE);
            }
            if (!ltr) horizontal.addComponent(strip, PREFERRED_SIZE, PREFERRED_SIZE, PREFERRED_SIZE);
            layout.setHorizontalGroup(horizontal);
            layout.setVerticalGroup(vertical);
            if (strip.getParent() != pane || !strip.isVisible() || strip.getPreferredSize().width <= 0) {
                release();
                return;
            }
            if (slot != null) {
                if (frame.getFrameIcon() != slot) frame.setFrameIcon(slot);
                if (frame.getFrameIcon() != slot || strip.getParent() != pane || pane.getLayout() != layout) {
                    release();
                    return;
                }
            }
            suppress();
            pane.revalidate();
            pane.repaint();
        }

        void sync() {
            if (strip == null) return;
            for (Control c : controls.values()) {
                // The maximize button also restores a maximized frame.
                // Its menu Action can be disabled while the button still works.
                c.light.setVisible(c.visible && c.kind.offered(frame));
                c.light.setEnabled(pane.isEnabled() && c.enabled && c.kind.offered(frame));
                c.light.setToolTipText(c.source.getToolTipText());
            }
        }

        void suppress() {
            if (strip == null || strip.getParent() != pane || pane.getLayout() != layout) return;
            for (Control c : controls.values()) {
                if (c.source.isVisible()) c.source.setVisible(false);
                if (c.source.isEnabled()) c.source.setEnabled(false);
            }
        }

        void release() {
            if (pane == null) return;
            if (metalClose != null) metalClose.removePropertyChangeListener("icon", changes);
            metalClose = null;
            palette = false;
            pane.removeContainerListener(children);
            pane.removePropertyChangeListener("componentOrientation", changes);
            pane.removePropertyChangeListener("enabled", changes);
            if (slot != null) {
                MetalSlot old = slot;
                slot = null;
                if (frame.getFrameIcon() == old) frame.setFrameIcon(old.original);
            }
            if (strip != null) {
                strip.changed = null;
                for (Control c : controls.values()) restore(c);
                if (pane.getLayout() == layout) pane.setLayout(previous);
                pane.remove(strip);
                pane.revalidate();
                pane.repaint();
                strip = null;
            }
            layout = null;
            previous = null;
            picture = null;
            menu = null;
            controls.clear();
            pane = null;
        }

        void detach() {
            frame.removeContainerListener(titles);
            if (pending != null) pending.restore();
            retiredUI = null;
            frame.removePropertyChangeListener(changes);
            release();
            frame.putClientProperty(OWNER, null);
        }
    }
}
