package org.macdows.title;

import java.awt.*;
import java.awt.event.*;
import java.beans.PropertyChangeListener;
import java.util.EnumMap;
import javax.swing.*;
import javax.swing.plaf.metal.MetalRootPaneUI;
import static javax.swing.GroupLayout.PREFERRED_SIZE;
import org.macdows.title.SwingTitle.Control;
import org.macdows.title.SwingTitle.Lights;
import org.macdows.title.SwingTitle.Kind;

/** JDK Metal client decorations only. Leave OS-decorated windows alone. */
final class MetalRootTitle implements HierarchyListener {
    private static long nextOrder;
    long shownOrder;
    private static final String TITLE = "javax.swing.plaf.metal.MetalTitlePane";
    private static final String LAYOUT = MetalRootPaneUI.class.getName() + "$MetalRootLayout";
    final JRootPane root;
    private final Window window;
    private Row row;
    private boolean closed;
    private final PropertyChangeListener changed = e -> refresh();

    MetalRootTitle(JRootPane root, Window window) {
        this.root = root;
        this.window = window;
    }

    void start() {
        // Named listeners run after Metal's general UI listener has finished
        // replacing its private title pane and installing the root layout.
        if (window instanceof JDialog) window.addHierarchyListener(this);
        root.addPropertyChangeListener("windowDecorationStyle", changed);
        root.addPropertyChangeListener("UI", changed);
        refresh();
    }

    // Synchronous even when a modal loop invokes a command before the
    // queued COMPONENT_SHOWN event. A reused dialog has a new place in order.
    @Override public void hierarchyChanged(HierarchyEvent e) {
        if (e.getChanged() == window && (e.getChangeFlags() & HierarchyEvent.SHOWING_CHANGED) != 0)
            shownOrder = window.isShowing() ? ++nextOrder : 0;
    }

    void close() {
        closed = true;
        if (window instanceof JDialog) window.removeHierarchyListener(this);
        root.removePropertyChangeListener("windowDecorationStyle", changed);
        root.removePropertyChangeListener("UI", changed);
        if (row != null) row.release();
    }

    private static boolean type(Object object, String name) {
        return object != null && object.getClass().getName().equals(name);
    }

    private void refresh() {
        if (row != null) row.release();
        int style = root.getWindowDecorationStyle();
        if (closed || style == JRootPane.NONE || root.getParent() != window ||
            !(window instanceof JFrame ? ((JFrame) window).isUndecorated() && style == JRootPane.FRAME :
                window instanceof JDialog && ((JDialog) window).isUndecorated() && style != JRootPane.FRAME) ||
            !type(root.getUI(), MetalRootPaneUI.class.getName()) ||
            !type(root.getLayout(), LAYOUT)) return;
        JLayeredPane layer = root.getLayeredPane();
        if (layer.getParent() != root || layer.getLayout() != null || layer.getBorder() != null) return;
        JComponent title = null;
        for (Component child : layer.getComponentsInLayer(JLayeredPane.FRAME_CONTENT_LAYER)) {
            if (!type(child, TITLE)) continue;
            if (title != null) return;
            title = (JComponent) child;
        }
        if (title == null || !title.isVisible() || !type(title.getLayout(), TITLE + "$TitlePaneLayout")) return;
        Row next = new Row(layer, title, (LayoutManager2) root.getLayout());
        if (next.identify()) {
            row = next;
            next.mount();
        }
    }

    private static Kind kind(Action command) {
        if (type(command, TITLE + "$CloseAction")) return Kind.CLOSE;
        if (type(command, TITLE + "$IconifyAction")) return Kind.MINIMIZE;
        if (type(command, TITLE + "$MaximizeAction") || type(command, TITLE + "$RestoreAction"))
            return Kind.MAXIMIZE;
        return null;
    }

    private static boolean soleAction(JButton button) {
        ActionListener[] actions = button.getActionListeners();
        return actions.length == 1 && actions[0] == button.getAction() && button.getAction() != null;
    }

    private final class Row extends ContainerAdapter implements LayoutManager2, ActionListener {
        final JLayeredPane layer;
        final JComponent title;
        final LayoutManager2 metal;
        final Lights strip = new Lights();
        final EnumMap<Kind, Control> controls = new EnumMap<>(Kind.class);
        final boolean frame = window instanceof JFrame;
        JMenuBar menu;
        GroupLayout line;
        boolean ltr, released;
        final WindowAdapter active = new WindowAdapter() {
            @Override public void windowActivated(WindowEvent e) { color(); }
            @Override public void windowDeactivated(WindowEvent e) { color(); }
        };
        final ComponentAdapter visible = new ComponentAdapter() {
            @Override public void componentShown(ComponentEvent e) { suppress(); }
        };
        // The group and MetalTitlePane are siblings in the root layout.
        // Mirror title visibility immediately, including hide/show in one EDT turn.
        final HierarchyListener titleVisibility = e -> {
            if ((e.getChangeFlags() & HierarchyEvent.SHOWING_CHANGED) != 0) syncTitle();
        };
        final PropertyChangeListener titleEnabled = e -> syncTitle();

        void syncTitle() {
            if (row != this) return;
            if (!title.isShowing() || !title.isEnabled()) controls.values().forEach(Control::cancelPress);
            strip.setVisible(title.isVisible());
            controls.values().forEach(this::sync);
        }

        final PropertyChangeListener buttonChange = e -> {
            if (row != this) return;
            switch (e.getPropertyName()) {
                case "model": release(); break;
                case "action":
                    if (e.getOldValue() instanceof Action)
                        ((Action) e.getOldValue()).removePropertyChangeListener(this.commandChange);
                    JButton button = (JButton) e.getSource();
                    Control c = controls.get(Kind.MAXIMIZE);
                    if (c == null || button != c.source || !valid(c)) { release(); return; }
                    // Metal swaps maximize/restore on the same button. A press
                    // made before the swap must not invoke the new action.
                    c.light.getModel().setArmed(false);
                    c.light.getModel().setPressed(false);
                    button.getAction().addPropertyChangeListener(this.commandChange);
                    sync(c);
                    break;
                case "ToolTipText": controls.values().forEach(this::sync); break;
            }
        };
        final PropertyChangeListener commandChange = e -> {
            if ("enabled".equals(e.getPropertyName()) && row == this)
                controls.values().forEach(this::sync);
        };

        Row(JLayeredPane layer, JComponent title, LayoutManager2 metal) {
            this.layer = layer;
            this.title = title;
            this.metal = metal;
        }

        boolean identify() {
            for (Component child : title.getComponents()) {
                if (frame && menu == null && type(child, TITLE + "$SystemMenuBar")) {
                    menu = (JMenuBar) child;
                    continue;
                }
                if (!(child instanceof JButton)) return false;
                JButton button = (JButton) child;
                if (!soleAction(button) || !button.isVisible() ||
                    button.isEnabled() != button.getAction().isEnabled()) return false;
                Kind role = kind(button.getAction());
                if (role == null || controls.containsKey(role)) return false;
                controls.put(role, new Control(role, button, button.getAction()));
            }
            if (!controls.containsKey(Kind.CLOSE)) return false;
            if (!frame) return controls.size() == 1;
            if (menu == null || menu.getMenuCount() != 1 || menu.getMenu(0) == null ||
                !controls.containsKey(Kind.MINIMIZE) ||
                (((JFrame)window).isResizable() && !controls.containsKey(Kind.MAXIMIZE))) return false;
            for (Control c : controls.values()) if (!valid(c)) return false;
            return true;
        }

        boolean valid(Control c) {
            Action a = c.source.getAction();
            if (!soleAction(c.source) || kind(a) != c.kind ||
                (c.kind != Kind.MAXIMIZE && c.command != a)) return false;
            if (!frame) return true;
            if (menu.getParent() != title || menu.getMenuCount() != 1 || menu.getMenu(0) == null) return false;
            // Menu actions are Metal's own independent references to this
            // particular window's commands, including both toggle actions.
            for (Component item : menu.getMenu(0).getMenuComponents())
                if (item instanceof JMenuItem && ((JMenuItem) item).getAction() == a) return true;
            return false;
        }

        void color() {
            String key;
            switch (root.getWindowDecorationStyle()) {
                case JRootPane.ERROR_DIALOG: key = "OptionPane.errorDialog.titlePane.background"; break;
                case JRootPane.QUESTION_DIALOG:
                case JRootPane.COLOR_CHOOSER_DIALOG:
                case JRootPane.FILE_CHOOSER_DIALOG: key = "OptionPane.questionDialog.titlePane.background"; break;
                case JRootPane.WARNING_DIALOG: key = "OptionPane.warningDialog.titlePane.background"; break;
                default: key = "activeCaption";
            }
            Color background = UIManager.getColor(window.isActive() ? key : "inactiveCaption");
            if (background != null) strip.setBackground(new Color(background.getRGB()));
        }

        void mount() {
            color();
            for (Control c : controls.values()) strip.add(c.light);
            layer.add(strip, JLayeredPane.FRAME_CONTENT_LAYER);
            if (row != this || title.getParent() != layer || strip.getParent() != layer ||
                root.getLayout() != metal || root.getLayeredPane() != layer) {
                release();
                return;
            }
            arrange();
            root.setLayout(this);
            layer.addContainerListener(this);
            title.addContainerListener(this);
            title.addHierarchyListener(titleVisibility);
            title.addPropertyChangeListener("enabled", titleEnabled);
            strip.changed = () -> {
                if (row == this && !ordered()) strip.retire(root);
            };
            window.addWindowListener(active);
            for (Control c : controls.values()) watch(c);
            suppress();
            root.revalidate();
            root.repaint();
        }

        void watch(Control c) {
            c.light.addActionListener(this);
            c.lock();
            c.source.addComponentListener(visible);
            c.source.addPropertyChangeListener(buttonChange);
            c.command.addPropertyChangeListener(commandChange);
            sync(c);
        }

        void sync(Control c) {
            Action command = c.source.getAction();
            boolean offered = c.source.getParent() == title &&
                (c.kind != Kind.MAXIMIZE || ((JFrame) window).isResizable());
            c.light.setVisible(offered);
            c.light.setEnabled(title.isEnabled() && offered && command != null && command.isEnabled());
            c.light.setToolTipText(c.source.getToolTipText());
        }

        boolean current() {
            return row == this && root.getParent() == window && root.getLayout() == this &&
                root.getLayeredPane() == layer && layer.getParent() == root &&
                layer.getLayout() == null && layer.getBorder() == null && title.getParent() == layer &&
                strip.getParent() == layer && type(title.getLayout(), TITLE + "$TitlePaneLayout");
        }

        boolean ordered() { return strip.ordered(controls, false, null); }

        void suppress() {
            if (!current()) return;
            for (Control c : controls.values()) {
                if (c.source.isVisible()) c.source.setVisible(false);
                if (c.source.isEnabled()) c.source.setEnabled(false);
            }
        }

        @Override public void actionPerformed(ActionEvent event) {
            if (!SwingTitle.acceptsInput(window)) return;
            if (!current()) { release(); return; }
            if (!title.isShowing() || !title.isEnabled()) return;
            if (!ordered()) { strip.retire(root); return; }
            for (Control c : controls.values()) {
                if (event.getSource() != c.light) continue;
                if (!valid(c)) { release(); return; }
                if (!c.light.isShowing() || !c.light.isEnabled() || c.light.getParent() != strip ||
                    c.source.getParent() != title || c.source.isVisible() || c.source.isEnabled() ||
                    !c.source.getAction().isEnabled()) return;
                c.source.getAction().actionPerformed(new ActionEvent(c.source, ActionEvent.ACTION_PERFORMED,
                    c.source.getActionCommand(), event.getWhen(), event.getModifiers()));
                return;
            }
        }

        @Override public void componentRemoved(ContainerEvent e) {
            if (row != this) return;
            Component child = e.getChild();
            if (e.getContainer() == layer) {
                if (child == title || child == strip) release();
                return;
            }
            for (Control c : controls.values()) {
                if (child != c.source || c.kind == Kind.CLOSE) continue;
                // When re-enabling resizing, Metal reinserts even the existing iconify button.
                c.light.setEnabled(false);
                c.light.setVisible(false);
                return;
            }
            release();
        }

        @Override public void componentAdded(ContainerEvent e) {
            if (row != this || e.getContainer() != title) return;
            if (e.getChild() instanceof JButton && soleAction((JButton) e.getChild())) {
                JButton button = (JButton) e.getChild();
                Kind role = kind(button.getAction());
                Control c = role == null ? null : controls.get(role);
                if (frame && role == Kind.MAXIMIZE && c == null) {
                    c = new Control(role, button, button.getAction());
                    if (!valid(c)) { release(); return; }
                    controls.put(role, c);
                    strip.add(c.light);
                    watch(c);
                } else if (c == null || c.source != button || !valid(c)) { release(); return; }
                sync(c);
                suppress();
                return;
            }
            release();
        }

        void release() {
            if (released) return;
            released = true;
            if (row == this) row = null;
            layer.removeContainerListener(this);
            title.removeContainerListener(this);
            title.removeHierarchyListener(titleVisibility);
            title.removePropertyChangeListener("enabled", titleEnabled);
            strip.changed = null;
            window.removeWindowListener(active);
            if (root.getLayout() == this) root.setLayout(metal);
            for (Control c : controls.values()) {
                c.source.removePropertyChangeListener(buttonChange);
                c.source.removeComponentListener(visible);
                c.unlock();
                c.command.removePropertyChangeListener(commandChange);
                if (c.source.getAction() != null) c.source.getAction().removePropertyChangeListener(commandChange);
                c.light.removeActionListener(this);
                Action a = c.source.getAction();
                if (a != null) c.source.setEnabled(a.isEnabled());
                c.source.setVisible(c.visible);
            }
            if (strip.getParent() == layer) layer.remove(strip);
            root.revalidate();
            root.repaint();
        }

        // MetalRootLayout owns the title row in the EXISTING layered pane.
        // Keep its menu, content, glass pane and sizing decisions. Only split
        // the title row, leaving the JDK text painter and drag target intact.
        void arrange() {
            ltr = layer.getComponentOrientation().isLeftToRight();
            line = new GroupLayout(layer);
            GroupLayout.SequentialGroup horizontal = line.createSequentialGroup();
            if (ltr) horizontal.addComponent(strip, PREFERRED_SIZE, PREFERRED_SIZE, PREFERRED_SIZE);
            horizontal.addComponent(title, 0, PREFERRED_SIZE, Short.MAX_VALUE);
            if (!ltr) horizontal.addComponent(strip, PREFERRED_SIZE, PREFERRED_SIZE, PREFERRED_SIZE);
            line.setHorizontalGroup(horizontal);
            line.setVerticalGroup(line.createSequentialGroup()
                .addGroup(line.createParallelGroup(GroupLayout.Alignment.LEADING, false)
                    .addComponent(title, PREFERRED_SIZE, PREFERRED_SIZE, PREFERRED_SIZE)
                    .addComponent(strip, 0, 0, Short.MAX_VALUE))
                .addGap(0, 0, Short.MAX_VALUE));
        }

        @Override public void layoutContainer(Container parent) {
            metal.layoutContainer(parent);
            if (!current()) { release(); return; }
            // A title hidden before its first display has no SHOWING_CHANGED.
            if (strip.isVisible() != title.isVisible()) syncTitle();
            if (!ordered()) {
                if (!strip.renew(controls, false, null, this) || !current()) { release(); return; }
                controls.values().forEach(this::sync);
            }
            if (ltr != layer.getComponentOrientation().isLeftToRight()) arrange();
            line.invalidateLayout(layer);
            line.layoutContainer(layer);
        }
        @Override public Dimension preferredLayoutSize(Container c) { return metal.preferredLayoutSize(c); }
        @Override public Dimension minimumLayoutSize(Container c) { return metal.minimumLayoutSize(c); }
        @Override public Dimension maximumLayoutSize(Container c) { return metal.maximumLayoutSize(c); }
        @Override public void addLayoutComponent(Component c, Object constraints) { metal.addLayoutComponent(c, constraints); }
        @Override public void addLayoutComponent(String name, Component c) { metal.addLayoutComponent(name, c); }
        @Override public void removeLayoutComponent(Component c) {
            metal.removeLayoutComponent(c);
            if (c == layer) release();
        }
        @Override public float getLayoutAlignmentX(Container c) { return metal.getLayoutAlignmentX(c); }
        @Override public float getLayoutAlignmentY(Container c) { return metal.getLayoutAlignmentY(c); }
        @Override public void invalidateLayout(Container c) { metal.invalidateLayout(c); }
    }
}
