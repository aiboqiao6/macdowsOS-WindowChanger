import java.awt.*;
import java.awt.event.*;
import java.io.*;
import javax.swing.*;
import org.macdows.title.SwingTitle;

/** Runs only on an inactive test desktop with the packaged native-frame agent. */
public final class LocalFrameCheck {
    private static native int[] geometry(String name);
    private static native int bottom(String name);
    private static void sizing(Window peer, boolean enabled) {
        String name = title(peer);
        int hit = bottom(name);
        expect(hit >= 0 && (hit == 15) == enabled, name + " resize=" + enabled + " hit=" + hit);
    }
    private static int checks, failed, closes;
    private static PrintWriter log;
    private static void expect(boolean ok, String label) {
        ++checks;
        if (!ok) ++failed;
        log.println((ok ? "PASS " : "FAIL ") + label);
    }
    private static String title(Window w) {
        return w instanceof Frame ? ((Frame) w).getTitle() : ((Dialog) w).getTitle();
    }
    private static void verify(Window w, Component body, int count, int stock) {
        String name = title(w);
        int[] live = geometry(name);
        Rectangle before = w.getBounds();
        Point origin = body.getLocationOnScreen();
        Dimension size = body.getSize();
        int slots = FrameProbe.layout(name);
        expect(slots == count, name + " auto " + slots);
        expect(SwingTitle.systemFrame(w, true) && FrameProbe.layout(name) == count, name + " idempotent");
        expect(SwingTitle.systemFrame(w, false) && FrameProbe.layout(name) == stock, name + " restore");
        w.validate();
        int[] restored = geometry(name);
        expect(live != null && java.util.Arrays.equals(live,restored), name + " geometry " +
               java.util.Arrays.toString(live) + " stock " + java.util.Arrays.toString(restored));
        expect(origin.equals(body.getLocationOnScreen()) && size.equals(body.getSize()) && before.equals(w.getBounds()),
               name + " stock body " + origin + " " + size + " restored " + body.getLocationOnScreen() + " " + body.getSize());
        expect(!SwingTitle.systemFrame(w, false), name + " no foreign release");
        expect(SwingTitle.systemFrame(w, true) && FrameProbe.layout(name) == count, name + " remount");
        w.validate();
        expect(origin.equals(body.getLocationOnScreen()) && size.equals(body.getSize()) && before.equals(w.getBounds()),
               name + " preserved");
    }
    private static void displayed(Window w, Component body) {
        w.add(body);
        w.setSize(540,310);
        w.setLocationByPlatform(true);
        w.setVisible(true);
    }
    private static void run() {
        JFrame frame = new JFrame("LocalFrame");
        JButton button = new JButton("Work");
        JMenuBar menu = new JMenuBar();
        menu.add(new JMenu("Item"));
        frame.setJMenuBar(menu);
        expect(!SwingTitle.systemFrame(frame, true), "uncreated peer");
        displayed(frame,button);
        Frame nativeMenu = new Frame("PeerMenu");
        nativeMenu.setMenuBar(FrameProbe.menu());
        Button work = new Button("Work");
        displayed(nativeMenu,work);
        Frame fixed = new Frame("FixedFrame");
        fixed.setResizable(false);
        Button action = new Button("Action");
        displayed(fixed,action);
        Frame bare = new Frame("NoFrame");
        bare.setUndecorated(true);
        displayed(bare,new Button("Own"));
        JFrame custom = new JFrame("MetalFrame");
        custom.setUndecorated(true);
        custom.getRootPane().setWindowDecorationStyle(JRootPane.FRAME);
        displayed(custom,new JButton("Own"));
        Dialog resizable = new Dialog(frame,"ResizableDialog",false);
        resizable.setResizable(true);
        Button secondary = new Button("Action");
        displayed(resizable,secondary);
        Dialog dialog = new Dialog(frame,"LocalDialog",false);
        dialog.setResizable(false);
        Button done = new Button("Close");
        dialog.addWindowListener(new WindowAdapter() {
            @Override public void windowClosing(WindowEvent e) { ++closes; }
        });
        displayed(dialog,done);
        FrameProbe.later(() -> {
            verify(frame,button,3,0);
            expect(frame.getJMenuBar() == menu && menu.isShowing(), "Swing menu retained");
            long first = FrameProbe.popup("PeerMenu",0);
            verify(nativeMenu,work,3,-3);
            expect(first > 0 && FrameProbe.popup("PeerMenu",0) == first, "native popup retained");
            MenuBar latest = FrameProbe.menu();
            nativeMenu.setMenuBar(latest);
            long next = FrameProbe.popup("PeerMenu",0);
            expect(next > 0 && SwingTitle.systemFrame(nativeMenu,false) &&
                   FrameProbe.popup("PeerMenu",0) == next && nativeMenu.getMenuBar() == latest, "latest menu returned");
            verify(fixed,action,2,0);
            verify(resizable,secondary,1,0);
            verify(dialog,done,1,0);
            expect(!SwingTitle.systemFrame(bare,true) && FrameProbe.layout("NoFrame") == -2, "bare excluded");
            expect(!SwingTitle.systemFrame(custom,true) && FrameProbe.layout("MetalFrame") == -2, "custom excluded");
            sizing(frame, true);
            sizing(fixed,false);
            sizing(dialog,false);
            sizing(resizable,true);
            dialog.setResizable(true);
            sizing(dialog,true);
            verify(dialog,done,1,0);
            sizing(dialog,true);
            dialog.setResizable(false);
            sizing(dialog,false);
            verify(dialog,done,1,0);
            fixed.setResizable(true);
            sizing(fixed,true);
            expect(FrameProbe.layout("FixedFrame") == 3, "fixed becomes resizable");
            fixed.setResizable(false);
            sizing(fixed,false);
            expect(FrameProbe.layout("FixedFrame") == 2, "fixed restored");
            frame.setResizable(false);
            expect(FrameProbe.layout("LocalFrame") == 2, "withdraw zoom");
            frame.setResizable(true);
            expect(FrameProbe.layout("LocalFrame") == 3, "restore zoom");
            fixed.dispose();
            expect(!SwingTitle.systemFrame(fixed,true), "destroyed peer");
            fixed.setVisible(true);
            FrameProbe.later(() -> {
                expect(FrameProbe.layout("FixedFrame") == 2, "recreated peer");
                // A restored parent can activate a visible owned dialog.
                // Exercise this independently of keyboard command routing.
                frame.setVisible(false);
                expect(!dialog.isShowing() && !resizable.isShowing(), "owned peers hidden with parent");
                frame.setVisible(true);
                expect(dialog.isShowing() && resizable.isShowing(), "owned peers restored with parent");
                expect(FrameProbe.layout("LocalDialog") == 1 && FrameProbe.layout("ResizableDialog") == 1,
                       "owned peer rows preserved");
                fixed.setVisible(false);
                dialog.setVisible(false);
                dialog.setVisible(true);
                dialog.toFront();
                FrameProbe.later(() -> {
                    expect(dialog.isActive() && FrameProbe.choose("LocalDialog",0), "select close");
                    FrameProbe.later(() -> {
                        expect(closes == 1 && dialog.isShowing(), "one close veto count=" + closes);
                        for (Window w : Window.getWindows()) if (w != frame) w.dispose();
                        frame.setVisible(false);
                        frame.setVisible(true);
                        frame.toFront();
                        FrameProbe.later(() -> command(frame, 2, Frame.MAXIMIZED_BOTH, () ->
                            command(frame, 2, Frame.NORMAL, () ->
                                command(frame, 1, Frame.ICONIFIED, LocalFrameCheck::finish))));
                    });
                });
            });
        });
    }
    private static void command(JFrame frame, int slot, int state, Runnable next) {
        expect(frame.isActive() && FrameProbe.choose(title(frame),slot), "select slot " + slot);
        FrameProbe.later(() -> {
            expect(frame.getExtendedState() == state, "frame state " + state + " got " + frame.getExtendedState());
            next.run();
        });
    }
    private static void finish() {
        for (Window w : Window.getWindows()) w.dispose();
        log.println("checks=" + checks + " failed=" + failed);
        System.exit(failed == 0 ? 0 : 1);
    }
    public static void main(String[] args) throws Exception {
        log = new PrintWriter(new FileWriter(new File(System.getProperty("user.home"),"local.log")),true);
        System.load(args[0]);
        Thread.setDefaultUncaughtExceptionHandler((thread, e) -> {
            e.printStackTrace(log);
            log.flush();
            System.exit(2);
        });
        try {
            SwingTitle.systemFrame(null, false);
            expect(false,"EDT required");
        } catch (IllegalStateException expected) {
            expect(true,"EDT required");
        }
        EventQueue.invokeLater(LocalFrameCheck::run);
    }
}
