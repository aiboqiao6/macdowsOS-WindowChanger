import java.awt.*;
import java.awt.event.*;
import java.awt.image.BufferedImage;
import java.io.*;
import java.nio.file.*;
import javax.imageio.ImageIO;
import javax.swing.*;
import org.macdows.title.SwingTitle;
import org.macdows.title.WindowPressCheck;

/** Real Java 21 decorated windows on the runner's non-input desktop. */
public class MetalRootCheck {
    static Path out;
    static JFrame frame;
    static JDialog dialog;
    static int closes, dismissals, tools, paints;
    static JButton tool;
    static Rectangle menuBefore, contentBefore;
    static JRootPane target;
    static String phase;
    static Runnable next;
    static boolean restored;

    static void require(boolean ok, String text) {
        if (!ok) throw new AssertionError(phase + " " + text);
    }
    static void log(String line) {
        try {
            Files.writeString(out.resolve("result.log"), line + System.lineSeparator(),
                StandardOpenOption.CREATE, StandardOpenOption.APPEND);
        } catch (IOException ex) { throw new UncheckedIOException(ex); }
    }
    static void fail(Throwable t) {
        try (var writer = new PrintWriter(out.resolve("error.log").toFile())) {
            t.printStackTrace(writer);
        } catch (Exception ex) { t.printStackTrace(); }
        System.exit(1);
    }
    static JComponent title(JRootPane root) {
        for (var c : root.getLayeredPane().getComponents())
            if ("javax.swing.plaf.metal.MetalTitlePane".equals(c.getClass().getName())) return (JComponent)c;
        throw new AssertionError("no Metal title");
    }
    static JComponent find(Container parent, String name) {
        for (var c : parent.getComponents()) if (("WindowChanger." + name).equals(c.getName())) return (JComponent)c;
        return null;
    }
    static JComponent strip(JRootPane root) { return find(root.getLayeredPane(), "Lights"); }
    static JButton light(JRootPane root, String role) { return (JButton)find(strip(root), role); }
    static JButton original(JComponent title, String command) {
        for (var c : title.getComponents())
            if (c instanceof JButton b && b.getAction().getClass().getName().endsWith("$" + command)) return b;
        throw new AssertionError("no original " + command);
    }
    static void check(JRootPane root) {
        JComponent t = title(root), group = strip(root);
        boolean main = root == frame.getRootPane();
        boolean active = !(restored && main);
        for (var c : t.getComponents()) if (c instanceof JButton b)
            require(active ? !b.isVisible() && !b.isEnabled() && !b.getModel().isEnabled() :
                b.isVisible() && b.isEnabled() == b.getAction().isEnabled(), "original " +
                b.getAction().getClass().getSimpleName() + " visible=" + b.isVisible() +
                " enabled=" + b.isEnabled() + " model=" + b.getModel().isEnabled());
        JLayeredPane layer = root.getLayeredPane();
        if (!active) {
            require(group == null && t.getX() == 0 && t.getWidth() == layer.getWidth(), "incomplete restore");
            return;
        }
        require(group != null && group.isShowing(), "missing group");
        require(group.getX() == 0 && group.getY() == t.getY() && group.getHeight() == t.getHeight() &&
            group.getWidth() == t.getX() && t.getWidth() + t.getX() == layer.getWidth(),
            "row group=" + group.getBounds() + " title=" + t.getBounds());
        int end = 8;
        for (String role : new String[]{"CLOSE","MINIMIZE","MAXIMIZE"}) {
            JButton b = light(root, role);
            boolean offered = role.equals("CLOSE") || main && (frame.isResizable() || !role.equals("MAXIMIZE"));
            if (!offered) {
                require(b == null || !b.isVisible(), "extra " + role);
                continue;
            }
            require(b != null && b.isShowing() && b.isEnabled() && b.getX() == end &&
                b.getWidth() == 20 && b.getHeight() >= 12, "wrong " + role + " " + b);
            if (!b.getModel().isPressed()) {
                int expected = role.equals("CLOSE") ? 0xff5f57 : role.equals("MINIMIZE") ? 0xffbd2e : 0x28c840;
                var pixels = new java.awt.image.BufferedImage(20, b.getHeight(), java.awt.image.BufferedImage.TYPE_INT_ARGB);
                Graphics g = pixels.createGraphics();
                try { b.paint(g); } finally { g.dispose(); }
                int mid = b.getHeight()/2;
                if (!SwingUtilities.getWindowAncestor(b).isActive()) expected = 0xb5b5b5;
                require(pixels.getRGB(14,mid) == (0xff000000 | expected), "role color " + role);
                if (!b.getModel().isRollover())
                    require(pixels.getRGB(10,mid) == (0xff000000 | expected), "idle center " + role);
                require(pixels.getRGB(3,mid) == 0 && pixels.getRGB(16,mid) == 0 &&
                    pixels.getRGB(4,mid) != 0 && pixels.getRGB(15,mid) != 0, "diameter " + role);
            }
            Point hit = SwingUtilities.convertPoint(b, b.getWidth()/2, b.getHeight()/2, layer);
            require(SwingUtilities.getDeepestComponentAt(layer, hit.x, hit.y) == b, "bad hit " + role);
            end += b.getWidth();
        }
        require(end == group.getWidth(), "group width " + end + "/" + group.getWidth());
        if (main) {
            JMenuBar system = null;
            for (var c : t.getComponents()) if (c instanceof JMenuBar m) system = m;
            require(system != null && system.isShowing() && system.getMenu(0).isEnabled(), "lost system menu");
            Point p = SwingUtilities.convertPoint(system, system.getWidth()/2, system.getHeight()/2, layer);
            require(SwingUtilities.isDescendingFrom(SwingUtilities.getDeepestComponentAt(layer,p.x,p.y),system),
                "system menu hit");
            if (frame.getJMenuBar() == null) {
                require(frame.getContentPane().getY() == t.getHeight(), "body displaced");
                return;
            }
            require(frame.getJMenuBar().getY() == t.getHeight() &&
                frame.getContentPane().getY() == frame.getJMenuBar().getY() + frame.getJMenuBar().getHeight() &&
                frame.getContentPane().getWidth() == layer.getWidth(), "menu/body displaced");
        }
    }
    static final class PaintRoot extends JRootPane {
        @Override protected void paintChildren(Graphics g) {
            if (isShowing() && !isPaintingForPrint() && target == this) {
                ++paints;
                check(this);
                if (next != null) {
                    var action = next;
                    next = null;
                    JComponent group = strip(this);
                    log("paint " + phase + " row=" + title(this).getBounds() + " lights=" +
                        (group == null ? "none" : group.getBounds()) + " ltr=" + getLayeredPane()
                        .getComponentOrientation().isLeftToRight() + " body=" + getContentPane().getBounds());
                    EventQueue.invokeLater(action);
                }
            }
            super.paintChildren(g);
        }
    }
    static void await(JRootPane pane, String name, Runnable action) {
        target = pane;
        phase = name;
        next = action;
        pane.repaint();
    }
    static void image(JRootPane pane,String name) {
        var picture = new BufferedImage(pane.getWidth(),pane.getHeight(),BufferedImage.TYPE_INT_RGB);
        Graphics2D g = picture.createGraphics();
        try {
            pane.printAll(g);
            ImageIO.write(picture,"png",out.resolve(name+".png").toFile());
        } catch (IOException e) { throw new UncheckedIOException(e); }
        finally { g.dispose(); }
    }
    static void drag() {
        var r = frame.getRootPane();
        var t = title(r);
        Point origin = frame.getLocationOnScreen();
        var p = SwingUtilities.convertPoint(t,t.getWidth()/2,t.getHeight()/2,frame);
        long time = System.currentTimeMillis();
        frame.dispatchEvent(new MouseEvent(frame,MouseEvent.MOUSE_PRESSED,time,InputEvent.BUTTON1_DOWN_MASK,
            p.x,p.y,origin.x+p.x,origin.y+p.y,1,false,MouseEvent.BUTTON1));
        frame.dispatchEvent(new MouseEvent(frame,MouseEvent.MOUSE_DRAGGED,time+50,InputEvent.BUTTON1_DOWN_MASK,
            p.x+45,p.y,origin.x+p.x+45,origin.y+p.y,0,false,MouseEvent.NOBUTTON));
        frame.dispatchEvent(new MouseEvent(frame,MouseEvent.MOUSE_RELEASED,time+100,0,
            p.x,p.y,origin.x+p.x+45,origin.y+p.y,1,false,MouseEvent.BUTTON1));
        Point after = frame.getLocationOnScreen();
        log("AWT drag dx=" + (after.x-origin.x) + " dy=" + (after.y-origin.y));
        require(after.x == origin.x + 45 && after.y == origin.y && closes == 0,"drag");
        JMenuBar system = null;
        for (var c : t.getComponents()) if (c instanceof JMenuBar m) system = m;
        var menu = system.getMenu(0);
        JMenuItem item = menu.getItem(menu.getItemCount()-1);
        require(item.getAction() == original(t,"CloseAction").getAction() && item.isEnabled(),"system Close disabled");
        item.doClick(0);
        require(closes == 1 && frame.isShowing(),"system Close");
        JButton green = light(r,"MAXIMIZE");
        var maximize = original(t,"MaximizeAction");
        maximize.getAction().setEnabled(false);
        require(!green.isEnabled() && !maximize.isEnabled(),"unavailable maximize");
        maximize.getAction().setEnabled(true);
        require(green.isEnabled() && !maximize.isEnabled() && !maximize.getModel().isEnabled(),"re-enable");
        state(Frame.MAXIMIZED_BOTH, "maximized", () -> {
            require(original(t,"RestoreAction") == maximize && light(r,"MAXIMIZE") == green,"restore action");
            state(Frame.NORMAL,"normal", () -> {
                require(original(t,"MaximizeAction") == maximize,"maximize action");
                state(Frame.ICONIFIED,"iconified", () -> {
                    state(Frame.NORMAL,"deiconified", MetalRootCheck::idle);
                    frame.setExtendedState(Frame.NORMAL);
                });
                light(r,"MINIMIZE").doClick(0);
            });
            green.doClick(0);
        });
        green.doClick(0);
    }
    static void state(int wanted, String name, Runnable action) {
        frame.addWindowStateListener(new WindowAdapter() {
            @Override public void windowStateChanged(WindowEvent event) {
                log("state " + event.getOldState() + " -> " + event.getNewState());
                if (event.getNewState() != wanted) return;
                frame.removeWindowStateListener(this);
                if (wanted == Frame.ICONIFIED) EventQueue.invokeLater(action);
                else await(frame.getRootPane(),name,action);
            }
        });
    }
    static void idle() {
        int[] changes = {0};
        var observer = new ComponentAdapter() {
            @Override public void componentMoved(ComponentEvent e) { ++changes[0]; }
            @Override public void componentResized(ComponentEvent e) { ++changes[0]; }
        };
        var r = frame.getRootPane();
        strip(r).addComponentListener(observer);
        title(r).addComponentListener(observer);
        var settle = new Timer(250, e -> {
            int before = paints;
            changes[0] = 0;
            long cpu = ProcessHandle.current().info().totalCpuDuration().orElseThrow().toMillis();
            var idle = new Timer(1600, done -> {
                long used = ProcessHandle.current().info().totalCpuDuration().orElseThrow().toMillis() - cpu;
                log("idle 1600ms paints=" + (paints-before) + " titleChanges=" + changes[0] + " JavaCpuMs=" + used);
                require(changes[0] == 0 && paints == before, "non-idle layout");
                require(closes == 1 && frame.isShowing(),"menu/drag");
                log("PASS Metal state, menu, drag and idle");
                frame.dispose();
                System.exit(0);
            });
            idle.setRepeats(false);
            idle.start();
        });
        settle.setRepeats(false);
        settle.start();
    }

    static int gestureWatches() {
        int count = 0;
        for (var listener : Toolkit.getDefaultToolkit().getAWTEventListeners(AWTEvent.WINDOW_STATE_EVENT_MASK)) {
            if (listener instanceof AWTEventListenerProxy proxy) listener = proxy.getListener();
            if (listener.getClass().getName().startsWith("org.macdows.title.")) ++count;
        }
        return count;
    }
    static void hold(JButton button) {
        var model = button.getModel();
        model.setArmed(true);
        model.setPressed(true);
        require(model.isPressed() && model.isArmed() && gestureWatches() == 1, "start gesture");
    }
    static void complete(JButton button) {
        var model = button.getModel();
        model.setPressed(false);
        model.setArmed(false);
        require(gestureWatches() == 0, "gesture watcher retained");
    }
    // AWT can leave isEnabled() true on an owner blocked by a modal
    // dialog. Exercise cached accessible commands inside the nested loop.
    static void showDuring(JDialog prompt, Runnable action) {
        EventQueue.invokeLater(() -> {
            try {
                require(prompt.isShowing() && prompt.isModal(), "prompt not shown");
                action.run();
            } finally {
                prompt.setVisible(false);
            }
        });
        prompt.setVisible(true);
    }
    static void modalAccess() {
        var desktop = new JDesktopPane();
        var doc = new JInternalFrame("Document", true, true, true, true);
        var input = new JTextField("preserved");
        doc.add(input);
        doc.setDefaultCloseOperation(WindowConstants.DO_NOTHING_ON_CLOSE);
        doc.addInternalFrameListener(new javax.swing.event.InternalFrameAdapter() {
            @Override public void internalFrameClosing(javax.swing.event.InternalFrameEvent event) { ++dismissals; }
        });
        frame.setContentPane(desktop);
        desktop.add(doc);
        doc.setSize(330, 105);
        doc.setVisible(true);
        frame.validate();
        input.select(1, 5);
        var r = frame.getRootPane();
        var rootRed = light(r, "CLOSE");
        var docRed = SwingCheck.light(doc, "CLOSE");
        var header = title(r);
        var group = strip(r);
        hold(rootRed);
        header.setVisible(false);
        boolean hidden = !group.isShowing();
        header.setVisible(true);
        complete(rootRed);
        log("title hidden=" + hidden + " stale=" + closes + " watches=" + gestureWatches());
        hold(rootRed);
        header.setEnabled(false);
        boolean disabled = !rootRed.isEnabled();
        header.setEnabled(true);
        complete(rootRed);
        log("title disabled=" + disabled + " stale=" + closes + " watches=" + gestureWatches());
        require(hidden && disabled && closes == 0 && strip(r) == group && rootRed.isEnabled(),
                "title handoff");
        frame.validate();
        check(r);
        var docHeader = SwingCheck.title(doc);
        hold(docRed);
        docHeader.setEnabled(false);
        require(!docRed.isEnabled() && rootRed.isEnabled(), "disabled document header");
        docRed.doClick(0);
        docHeader.setEnabled(true);
        complete(docRed);
        require(docRed.isEnabled() && dismissals == 0, "document header stale");
        log("document title restored stale=" + dismissals + " watches=" + gestureWatches());
        var rootAction = rootRed.getAccessibleContext().getAccessibleAction();
        var docAction = docRed.getAccessibleContext().getAccessibleAction();
        var deferred = new JDialog(frame, "Delayed title");
        deferred.setSize(270, 120);
        var dr = deferred.getRootPane();
        title(dr).setVisible(false);
        deferred.setVisible(true);
        require(!strip(dr).isShowing(), "orphan lights at first display");
        title(dr).setVisible(true);
        deferred.validate();
        check(dr);
        log("deferred title restored left=" + strip(dr).getX());
        deferred.dispose();
        var other = new JFrame("Independent");
        int[] calls = {0, 0, 0};
        other.setDefaultCloseOperation(WindowConstants.DO_NOTHING_ON_CLOSE);
        other.addWindowListener(new WindowAdapter() {
            @Override public void windowClosing(WindowEvent e) { ++calls[0]; }
        });
        other.setSize(320, 150);
        other.setVisible(true);
        var peerRed = light(other.getRootPane(), "CLOSE");
        var child = new JDialog(frame, "Confirm", Dialog.ModalityType.DOCUMENT_MODAL);
        child.setDefaultCloseOperation(WindowConstants.DO_NOTHING_ON_CLOSE);
        child.setSize(280, 130);
        child.addWindowListener(new WindowAdapter() {
            @Override public void windowClosing(WindowEvent e) { ++calls[1]; }
        });
        var ok = new JButton("OK");
        ok.addActionListener(e -> ++calls[2]);
        child.add(ok);
        // A nested event loop may close the prompt before its queued
        // COMPONENT_SHOWN event. Latch cancellation at the first callback.
        int[] interrupted = {0};
        for (var red : new JButton[]{rootRed, docRed}) {
            hold(red);
            showDuring(child, () -> {
                if (!red.getModel().isPressed() && !red.getModel().isArmed() && gestureWatches() == 0)
                    ++interrupted[0];
            });
            complete(red);
        }
        log("early modal cancellations=" + interrupted[0] + " root=" + closes +
            " document=" + dismissals + " watches=" + gestureWatches());
        require(interrupted[0] == 2 && closes == 0 && dismissals == 0, "early modal return");
        hold(peerRed);
        showDuring(child, () -> require(peerRed.getModel().isPressed(), "unrelated document cancelled"));
        require(peerRed.getModel().isPressed(), "unrelated dialog return");
        peerRed.getModel().setArmed(false);
        complete(peerRed);
        showDuring(child, () -> {
            var prompt = child.getRootPane();
            var red = light(prompt, "CLOSE");
            hold(red);
            title(prompt).setVisible(false);
            require(!strip(prompt).isShowing(), "orphan prompt lights");
            red.doClick(0);
            title(prompt).setVisible(true);
            complete(red);
            require(red.isShowing() && calls[1] == 0, "prompt stale");
            log("dialog restored stale=" + calls[1] + " watches=" + gestureWatches());
            require(rootAction.doAccessibleAction(0) && docAction.doAccessibleAction(0), "accessible dispatch");
            peerRed.doClick(0);
            light(child.getRootPane(), "CLOSE").doClick(0);
            ok.doClick(0);
            log("access document ownerEnabled=" + frame.isEnabled() + " root=" + closes +
                " document=" + dismissals + " peer=" + calls[0] + " child=" + calls[1] + " ok=" + calls[2]);
        });
        require(closes == 0 && dismissals == 0 && calls[0] == 1 && calls[1] == 1 && calls[2] == 1,
            "document scope");
        showDuring(child, () -> {
            var m = docRed.getModel();
            m.setArmed(true);
            m.setPressed(true);
            require(!m.isPressed() && !m.isArmed() && gestureWatches() == 0, "press started while blocked");
            var nested = new JDialog(child, "Nested", Dialog.ModalityType.APPLICATION_MODAL);
            nested.setSize(240, 110);
            showDuring(nested, () -> {
                rootRed.doClick(0);
                peerRed.doClick(0);
                light(child.getRootPane(), "CLOSE").doClick(0);
                require(calls[1] == 1 && calls[0] == 1 && closes == 0, "application scope");
                light(nested.getRootPane(), "CLOSE").doClick(0);
                require(!nested.isShowing(), "nested close rejected");
            });
            nested.dispose();
            light(child.getRootPane(), "CLOSE").doClick(0);
            require(calls[1] == 2, "child not restored");
        });
        complete(docRed);
        require(dismissals == 0, "blocked gesture escaped");
        other.setVisible(false);
        other.setModalExclusionType(Dialog.ModalExclusionType.APPLICATION_EXCLUDE);
        other.setVisible(true);
        child.setModalityType(Dialog.ModalityType.APPLICATION_MODAL);
        showDuring(child, () -> {
            rootRed.doClick(0);
            peerRed.doClick(0);
            require(closes == 0 && calls[0] == 2, "application exclusion");
        });
        log("scope nested child=" + calls[1] + " independent and excluded=" + calls[0] +
            " blocked root=" + closes + " blocked document=" + dismissals + " watches=" + gestureWatches());
        var sibling = new JDialog(frame, "Sibling", Dialog.ModalityType.APPLICATION_MODAL);
        sibling.setSize(270, 120);
        var siblingCloses = new int[1];
        sibling.setDefaultCloseOperation(WindowConstants.DO_NOTHING_ON_CLOSE);
        sibling.addWindowListener(new WindowAdapter() {
            @Override public void windowClosing(WindowEvent e) { ++siblingCloses[0]; }
        });
        showDuring(child, () -> showDuring(sibling, () -> {
            light(child.getRootPane(), "CLOSE").doClick(0);
            light(sibling.getRootPane(), "CLOSE").doClick(0);
            require(calls[1] == 2 && siblingCloses[0] == 1, "newer sibling");
        }));
        showDuring(sibling, () -> showDuring(child, () -> {
            light(sibling.getRootPane(), "CLOSE").doClick(0);
            light(child.getRootPane(), "CLOSE").doClick(0);
            require(calls[1] == 3 && siblingCloses[0] == 1, "reused sibling");
        }));
        sibling.setModalityType(Dialog.ModalityType.DOCUMENT_MODAL);
        showDuring(child, () -> showDuring(sibling, () -> {
            light(sibling.getRootPane(), "CLOSE").doClick(0);
            light(child.getRootPane(), "CLOSE").doClick(0);
            require(calls[1] == 4 && siblingCloses[0] == 1, "weaker sibling");
        }));
        log("scope siblings first=" + (calls[1] - 2) + " second=" + siblingCloses[0] +
            " order=second,first,stronger listeners=" + gestureWatches());
        sibling.dispose();
        child.dispose();
        other.dispose();
        require(rootAction.doAccessibleAction(0) && docAction.doAccessibleAction(0), "new commands");
        require(closes == 1 && dismissals == 1 && "rese".equals(input.getSelectedText()) && gestureWatches() == 0,
            "new request or selection");
        require(rootRed == light(r, "CLOSE") && docRed == SwingCheck.light(doc, "CLOSE") &&
            frame.getJMenuBar().getMenu(0).isEnabled(), "title or menu changed");
        SwingTitle.stop();
        require(strip(r) == null && SwingCheck.find(SwingCheck.title(doc), "WindowChanger.Lights") == null,
                "detach both");
        log("PASS Metal cached commands, modal scopes, menu, selection, fresh close and detach");
        frame.dispose();
        System.exit(0);
    }

    static void interruptions() {
        var r = frame.getRootPane();
        var desktop = new JDesktopPane();
        var doc = new JInternalFrame("Document", true, true, true, true);
        var input = new JTextField("preserved");
        doc.add(input);
        doc.setDefaultCloseOperation(WindowConstants.DO_NOTHING_ON_CLOSE);
        doc.addInternalFrameListener(new javax.swing.event.InternalFrameAdapter() {
            @Override public void internalFrameClosing(javax.swing.event.InternalFrameEvent event) { ++dismissals; }
        });
        frame.setContentPane(desktop);
        desktop.add(doc);
        doc.setSize(330, 105);
        doc.setVisible(true);
        frame.validate();
        input.select(1, 5);
        var rootRed = light(r, "CLOSE");
        var docRed = SwingCheck.light(doc, "CLOSE");
        var child = new JDialog(frame, "Confirm", Dialog.ModalityType.DOCUMENT_MODAL);
        child.setSize(240, 100);
        int[] shown = {0};
        child.addComponentListener(new ComponentAdapter() {
            @Override public void componentShown(ComponentEvent e) {
                require(child.isShowing() && child.isModal(), "modal round trip");
                ++shown[0];
                child.setVisible(false);
            }
        });
        for (var red : new JButton[]{rootRed, docRed}) {
            require(red.isShowing() && red.isEnabled(), "current red");
            hold(red);
            child.setVisible(true);
            log("modal shown=" + shown[0] + " pressed=" + red.getModel().isPressed() +
                " armed=" + red.getModel().isArmed() + " ownerActive=" + frame.isActive());
            complete(red);
        }
        child.dispose();
        log("after modal root=" + closes + " document=" + dismissals);
        require(shown[0] == 2 && closes == 0 && dismissals == 0, "delayed close");
        for (var red : new JButton[]{rootRed, docRed}) {
            hold(red);
            SwingTitle.cancelWindowPress(child);
            require(red.getModel().isPressed(), "unrelated window cancelled press");
            if (!WindowPressCheck.enabled()) SwingTitle.cancelWindowPress(frame);
            WindowPressCheck.expect(1);
            frame.setEnabled(false);
            frame.setEnabled(true);
            complete(red);
        }
        WindowPressCheck.expect(0);
        log((WindowPressCheck.enabled() ? "native" : "host") + " owner disable round trip root=" +
            closes + " document=" + dismissals);
        if (WindowPressCheck.enabled()) {
            require(closes == 0 && dismissals == 0, "release after silent owner change");
            var peer = new JDialog(frame, "Unrelated", false);
            peer.setSize(270, 120);
            peer.setDefaultCloseOperation(WindowConstants.DO_NOTHING_ON_CLOSE);
            int[] peerCalls = {0};
            peer.addWindowListener(new WindowAdapter() {
                @Override public void windowClosing(WindowEvent event) { ++peerCalls[0]; }
            });
            peer.setVisible(true);
            var peerRed = light(peer.getRootPane(), "CLOSE");
            require(peerRed != null, "no peer dialog title");
            hold(peerRed);
            WindowPressCheck.expect(1);
            peer.setEnabled(false);
            peer.setEnabled(true);
            complete(peerRed);
            require(peerCalls[0] == 0, "stale peer dialog call");
            hold(peerRed);
            rootRed.getModel().setArmed(true);
            rootRed.getModel().setPressed(true);
            WindowPressCheck.expect(2);
            frame.setEnabled(false);
            frame.setEnabled(true);
            rootRed.getModel().setPressed(false);
            rootRed.getModel().setArmed(false);
            WindowPressCheck.expect(1);
            require(peerRed.getModel().isPressed() && gestureWatches() == 1 && closes == 0,
                    "overlapping windows shared a press");
            complete(peerRed);
            log("native overlap observers=2,1,0");
            require(peerCalls[0] == 1 && closes == 0 && dismissals == 0, "independent owner state");
            WindowPressCheck.expect(0);
            peer.dispose();
            log("native dialog stale=0 fresh=1 observers=0");
        }
        hold(docRed);
        frame.setEnabled(false);
        try {
            complete(docRed);
            rootRed.doClick(0);
            docRed.doClick(0);
        } finally { frame.setEnabled(true); }
        log("including clicks while owner disabled root=" + closes + " document=" + dismissals);
        hold(docRed);
        doc.setEnabled(false);
        doc.setEnabled(true);
        complete(docRed);
        doc.setEnabled(false);
        try { docRed.doClick(0); }
        finally { doc.setEnabled(true); }
        log("including disabled internal frame root=" + closes + " document=" + dismissals +
            " watches=" + gestureWatches());
        require(closes == 0 && dismissals == 0 && gestureWatches() == 0, "disabled command");
        hold(docRed);
        doc.setVisible(false);
        doc.setVisible(true);
        complete(docRed);
        require(dismissals == 0 && SwingCheck.light(doc, "CLOSE") == docRed, "hidden document");
        hold(docRed);
        try {
            doc.setMaximum(true);
            require(doc.isMaximum(), "maximize document");
            doc.setMaximum(false);
        } catch (java.beans.PropertyVetoException e) { throw new AssertionError(e); }
        complete(docRed);
        require(!doc.isMaximum() && dismissals == 0 && SwingCheck.light(doc, "CLOSE") == docRed,
            "old press after document state change");
        log("document hide and maximize round trips stale=" + dismissals + " watches=" + gestureWatches());
        hold(rootRed);
        state(Frame.MAXIMIZED_BOTH, "modal-max", () -> {
            state(Frame.NORMAL, "modal-normal", () -> {
                complete(rootRed);
                require(closes == 0 && rootRed == light(r, "CLOSE"), "old press after state change");
                require("rese".equals(input.getSelectedText()), "selection");
                check(r);
                rootRed.doClick(0);
                hold(docRed);
                doc.setTitle("Document edited");
                require(docRed.getModel().isPressed() && docRed.getModel().isArmed(), "title edit interrupted press");
                complete(docRed);
                require(closes == 1 && dismissals == 1, "fresh commands");
                hold(docRed);
                SwingTitle.stop();
                require(gestureWatches() == 0 && !docRed.getModel().isPressed(), "watcher after detach");
                WindowPressCheck.expect(0);
                if (WindowPressCheck.enabled()) log("native detach observers=0");
                require(strip(r) == null && SwingCheck.find(SwingCheck.title(doc), "WindowChanger.Lights") == null,
                    "detach both titles");
                log("PASS Metal modal, document visibility, window states, selection, fresh commands and detach");
                frame.dispose();
                System.exit(0);
            });
            frame.setExtendedState(Frame.NORMAL);
        });
        frame.setExtendedState(Frame.MAXIMIZED_BOTH);
    }
    static void start(String mode) {
        JFrame.setDefaultLookAndFeelDecorated(true);
        JDialog.setDefaultLookAndFeelDecorated(true);
        frame = new JFrame("Metal document") {
            @Override protected JRootPane createRootPane() { return new PaintRoot(); }
        };
        frame.setDefaultCloseOperation(JFrame.DO_NOTHING_ON_CLOSE);
        frame.addWindowListener(new WindowAdapter() {
            @Override public void windowClosing(WindowEvent e) { ++closes; }
        });
        var bar = new JMenuBar();
        bar.add(new JMenu("File"));
        frame.setJMenuBar(bar);
        tool = new JButton("Keep action");
        tool.addActionListener(e -> ++tools);
        var body = new JPanel();
        body.add(tool);
        frame.setContentPane(body);
        frame.setSize(520,200);
        var r = frame.getRootPane();
        if ("metal-access".equals(mode)) {
            await(r, "access", MetalRootCheck::modalAccess);
            frame.setVisible(true);
            return;
        }
        if ("metal-modal".equals(mode)) {
            await(r, "modal", MetalRootCheck::interruptions);
            frame.setVisible(true);
            return;
        }
        if ("metal-state".equals(mode)) {
            frame.setLocationByPlatform(true);
            await(r, "movable", MetalRootCheck::drag);
            frame.setVisible(true);
            return;
        }
        await(r, "main", () -> {
            image(r,"main");
            light(r,"CLOSE").doClick(0);
            require(closes == 1 && frame.isShowing(), "close veto");
            tool.doClick(0);
            require(tools == 1, "body action");
            frame.applyComponentOrientation(ComponentOrientation.RIGHT_TO_LEFT);
            frame.setResizable(false);
            frame.setSize(470,215);
            await(r,"rtl-fixed", MetalRootCheck::rebuild);
        });
        frame.setVisible(true);
    }
    static void rebuild() {
        var r = frame.getRootPane();
        var old = light(r,"CLOSE");
        image(r,"rtl");
        r.setWindowDecorationStyle(JRootPane.NONE);
        require(strip(r) == null, "group outlived decoration");
        r.setWindowDecorationStyle(JRootPane.FRAME);
        old.doClick(0);
        require(!old.isShowing() && closes == 1, "stale after decoration swap");
        await(r, "rebuilt-fixed", () -> {
            var red = light(r,"CLOSE");
            frame.setResizable(true);
            frame.applyComponentOrientation(ComponentOrientation.LEFT_TO_RIGHT);
            checkAction(r);
            require(red == light(r,"CLOSE"), "adding maximize replaced close");
            await(r, "new-ui", MetalRootCheck::stripRefresh);
        });
    }
    static void checkAction(JRootPane r) {
        require(light(r,"MAXIMIZE").isVisible() && light(r,"MAXIMIZE").isEnabled(), "lost maximize");
    }
    static void stripRefresh() {
        var r = frame.getRootPane();
        var group = strip(r);
        var red = light(r, "CLOSE");
        var close = original(title(r), "CloseAction");
        int[] reenabled = {0};
        close.addPropertyChangeListener("enabled", e -> { if (Boolean.TRUE.equals(e.getNewValue())) ++reenabled[0]; });
        red.getModel().setArmed(true);
        red.getModel().setPressed(true);
        // A skin can reorder siblings without emitting a ContainerEvent.
        group.setComponentZOrder(red, group.getComponentCount() - 1);
        red.getModel().setPressed(false);
        log("stale close after reorder=" + (closes - 1));
        require(closes == 1 && !close.isVisible() && !close.isEnabled(), "reordered press reached Close");
        await(r, "reordered", () -> {
            red.doClick(0);
            require(closes == 1 && light(r, "CLOSE") != red, "retired red still active");
            var current = light(r, "CLOSE");
            strip(r).removeAll();
            current.doClick(0);
            require(closes == 1 && !close.isVisible() && !close.isEnabled(), "cleared row reached Close");
            await(r, "refilled", () -> {
                current.doClick(0);
                require(closes == 1 && light(r, "CLOSE") != current && reenabled[0] == 0, "lamp handoff");
                log("replaced lamps, stale deliveries=0 original re-enables=" + reenabled[0]);
                child();
            });
        });
    }
    static void child() {
        dialog = new JDialog(frame,"Owned dialog",false) {
            @Override protected JRootPane createRootPane() { return new PaintRoot(); }
        };
        dialog.addWindowListener(new WindowAdapter() {
            @Override public void windowClosing(WindowEvent e) { ++dismissals; }
        });
        dialog.setDefaultCloseOperation(JDialog.DO_NOTHING_ON_CLOSE);
        dialog.setSize(320,128);
        var d = dialog.getRootPane();
        await(d, "dialog", () -> {
            var red = light(d,"CLOSE");
            red.doClick(0);
            require(dismissals == 1 && closes == 1 && dialog.isShowing(), "dialog veto");
            d.setWindowDecorationStyle(JRootPane.WARNING_DIALOG);
            red.doClick(0);
            require(dismissals == 1, "stale dialog");
            await(d,"warning", () -> {
                image(d,"dialog");
                dialog.setDefaultCloseOperation(JDialog.DISPOSE_ON_CLOSE);
                light(d,"CLOSE").doClick(0);
                require(dismissals == 2 && !dialog.isDisplayable() && frame.isShowing(), "child disposal");
                await(frame.getRootPane(),"return",MetalRootCheck::handoff);
            });
        });
        dialog.setVisible(true);
    }
    static void handoff() {
        var r = frame.getRootPane();
        var close = original(title(r),"CloseAction");
        var red = light(r,"CLOSE");
        red.getModel().setArmed(true);
        red.getModel().setPressed(true);
        ActionListener other = e -> ++tools;
        close.addActionListener(other);
        red.getModel().setPressed(false);
        require(closes == 1 && tools == 1 && strip(r) == null && close.isEnabled() && close.isVisible(),
            "command handoff");
        close.removeActionListener(other);
        r.updateUI();
        await(r,"rebind", () -> {
            menuBefore = frame.getJMenuBar().getBounds();
            contentBefore = frame.getContentPane().getBounds();
            var stale = light(r,"CLOSE");
            restored = true;
            SwingTitle.stop();
            stale.doClick(0);
            await(r, "restored", () -> {
                require(menuBefore.equals(frame.getJMenuBar().getBounds()) &&
                    contentBefore.equals(frame.getContentPane().getBounds()),"body changed after detach");
                require(closes == 1 && tools == 1, "stale after detach");
                original(title(r),"CloseAction").doClick(0);
                require(closes == 2, "restored original");
                log("PASS Metal root paints=" + paints + " mainClose=" + closes +
                    " dialogClose=" + dismissals + " tools=" + tools);
                frame.dispose();
                System.exit(0);
            });
        });
    }

    public static void main(String[] args) throws Exception {
        out = Path.of(args[0]);
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> fail(error));
        UIManager.setLookAndFeel("javax.swing.plaf.metal.MetalLookAndFeel");
        EventQueue.invokeLater(() -> start(args.length > 1 ? args[1] : "metal-root"));
    }
}
