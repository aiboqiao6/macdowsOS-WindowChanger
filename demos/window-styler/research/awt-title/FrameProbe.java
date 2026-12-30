import java.awt.*;
import java.awt.event.*;
import java.io.*;
import javax.swing.*;

public final class FrameProbe {
    private static final PrintWriter log = openLog();
    private static PrintWriter openLog() {
        try { return new PrintWriter(new FileWriter(new File(System.getProperty("user.home"), "peer.log")), true); }
        catch (IOException e) { throw new UncheckedIOException(e); }
    }
    private static Window veto;
    private static int vetoes;
    static void show(Window w, Component business) {
        w.addWindowListener(new WindowAdapter() {
            @Override public void windowClosing(WindowEvent e) {
                log.println(w.getName() + " closing");
                if (w == veto) {
                    veto = null;
                    ++vetoes;
                    return;
                }
                w.dispose();
            }
            @Override public void windowOpened(WindowEvent e) {
                log.println(w.getName() + " opened " + w.getInsets() + " " + business.getBounds());
            }
        });
        w.add(business);
        w.setSize(490, 310);
        w.setLocationByPlatform(true);
        w.setVisible(true);
    }
    static MenuBar menu() {
        MenuBar bar = new MenuBar();
        Menu file = new Menu("File");
        MenuItem action = new MenuItem("Action");
        action.addActionListener(e -> { ++activated; log.println("native action"); });
        file.add(action);
        bar.add(file);
        return bar;
    }
    static native int layout(String title);
    private static native boolean extension(String title, boolean install);
    static native long popup(String title, int index);
    static native boolean choose(String title, int index);
    private static int checks, failed, activated;
    static void check(boolean ok, String label) {
        ++checks;
        if (!ok) ++failed;
        log.println((ok ? "PASS " : "FAIL ") + label);
    }
    static void verify(String name, int expected) {
        int actual = layout(name);
        check(actual == expected, name + " expected=" + expected + " got=" + actual);
    }
    static void later(Runnable action) {
        Timer t = new Timer(220, e -> action.run());
        t.setRepeats(false);
        t.start();
    }
    static void select(Window window, int index, Runnable after) {
        // SC_KEYMENU enters the active peer's menu, even when dispatched
        // to a different HWND. Wait for the AWT activation notification.
        if (!window.isActive()) {
            window.addWindowListener(new WindowAdapter() {
                @Override public void windowActivated(WindowEvent e) {
                    window.removeWindowListener(this);
                    EventQueue.invokeLater(() -> {
                        if (window.isActive()) select(window, index, after);
                        else check(false, "peer lost activation " + window.getName());
                    });
                }
            });
            // On a non-input desktop toFront alone may leave the previous
            // peer active. Re-show this test window and wait for activation.
            window.setVisible(false);
            window.setVisible(true);
            window.toFront();
            return;
        }
        check(choose(window.getName(), index), "select " + window.getName() + " slot " + index);
        later(after);
    }
    private static native int nativeMenu(String title, int action);
    static void independent() {
        final String name = "ExtensionOwner";
        Frame f = new Frame(name);
        f.setName(name);
        f.setMenuBar(menu());
        f.addNotify();
        check(nativeMenu(name, 0) == 1, "attach independent native commands before show");
        f.addWindowListener(new WindowAdapter() {
            @Override public void windowClosing(WindowEvent e) {
                if (veto == f) return;
                check(nativeMenu(name, 5) == 1, "restore extension and peer menus at original indices");
                log.println("checks=" + checks + " failed=" + failed);
            }
        });
        show(f, new Button("Apply"));
        later(() -> {
            check(popup(name, 0) > 0 && popup(name, 1) > 0, "original Java and extension popups");
            check(nativeMenu(name, 6) == 1 && nativeMenu(name, 7) == 1, "refresh independent command state");
            select(f, 6, () -> {
                check(nativeMenu(name, 1) == 1 && activated == 0, "native direct command only");
                select(f, 5, () -> {
                    check(nativeMenu(name, 2) == 1 && activated == 0, "same-number popup command only");
                    veto = f;
                    nativeMenu(name, 3);
                    select(f, 0, () -> {
                        log.println("interrupted=" + nativeMenu(name, 4) + " details=" + nativeMenu(name, 2) +
                                    " vetoes=" + vetoes + " active=" + f.isActive());
                        check(nativeMenu(name, 4) == 1 && vetoes == 0 && nativeMenu(name, 2) == 1,
                              "disabled red cannot invoke native Details");
                        select(f, 0, () -> {
                            log.println("after new red details=" + nativeMenu(name, 2) + " vetoes=" + vetoes);
                            check(vetoes == 1 && f.isDisplayable(), "new red reaches close veto once");
                            select(f, 4, () -> check(activated == 1 && nativeMenu(name, 1) == 1 &&
                                nativeMenu(name, 2) == 1, "Java command remains independent"));
                        });
                    });
                });
            });
        });
    }
    static void menus() {
        final String name = "MenuOwner";
        Frame f = new Frame(name);
        f.setName(name);
        MenuBar initial = menu();
        Menu second = new Menu("Edit");
        MenuItem edit = new MenuItem("Edit action");
        edit.addActionListener(e -> activated += 10);
        second.add(edit);
        initial.add(second);
        f.setMenuBar(initial);
        f.addNotify();
        check(extension(name,true), "append native string popup before show");
        final long[] last = {0};
        f.addWindowListener(new WindowAdapter() {
            @Override public void windowClosing(WindowEvent e) {
                if (veto == f) return;
                check(layout(name) == -3 && last[0] > 0 && popup(name,0) == last[0] && popup(name,1) == 0,
                      "latest original popup restored");
                log.println("checks=" + checks + " failed=" + failed);
            }
        });
        show(f, new Button("Apply"));
        later(() -> {
            verify(name,3);
            long file = popup(name,0), editMenu = popup(name,1);
            check(file > 0 && editMenu > 0 && file != editMenu, "original popups");
            if (failed > 0) return;
            check(popup(name,2) > 0, "mixed menu retains extension");
            select(f,6,() -> {
                check(activated == 1, "native popup invokes File command");
                check(extension(name,false) && popup(name,2) == 0, "remove extension by original index");
                verify(name,3);
                initial.remove(0);
                verify(name,3);
                check(initial.getMenu(0) == second && popup(name,0) == editMenu && popup(name,1) == 0,
                      "remove by original index");
                second.setEnabled(false);
                check(popup(name,0) == -editMenu, "disabled");
                second.setEnabled(true);
                second.setLabel("Document and selection");
                Menu added = new Menu("More");
                added.add(new MenuItem("Settings"));
                initial.add(added);
                check(popup(name,0) == editMenu && popup(name,1) > 0, "rename and append");
                f.setResizable(false);
                verify(name,2);
                select(f,3,() -> {
                    check(activated == 11, "Edit command after removing first menu");
                    initial.remove(1);
                    initial.remove(0);
                    check(popup(name,0) == 0, "empty bar");
                    verify(name,2);
                    f.setMenuBar(null);
                    verify(name,2);
                    f.setMenuBar(menu());
                    last[0] = popup(name,0);
                    check(last[0] > 0, "replace bar");
                    verify(name,2);
                    veto=f;
                    select(f,0,() -> check(vetoes == 1 && f.isDisplayable(), "red veto with menu"));
                });
            });
        });
    }
    static void run(boolean exercise) {
        JFrame root = new JFrame("Swing");
        root.setDefaultCloseOperation(WindowConstants.DISPOSE_ON_CLOSE);
        root.setName("Swing");
        root.addWindowStateListener(e -> log.println("Swing state=" + e.getNewState()));
        JMenuBar swing = new JMenuBar();
        JMenu file = new JMenu("File");
        JMenuItem action = new JMenuItem("Action");
        action.addActionListener(e -> ++activated);
        file.add(action);
        swing.add(file);
        root.setJMenuBar(swing);
        show(root, new JTextArea("Document"));
        Frame[] frames = new Frame[2];
        Dialog[] dialogs = new Dialog[2];
        for (boolean resize : new boolean[]{true, false}) {
            String suffix = resize ? "Resizable" : "Fixed";
            Frame f = new Frame("Frame" + suffix);
            frames[resize ? 0 : 1] = f;
            f.setName(f.getTitle());
            f.setResizable(resize);
            show(f, new Button("Apply"));
            Dialog d = new Dialog(f, "Dialog" + suffix);
            dialogs[resize ? 0 : 1] = d;
            d.setName(d.getTitle());
            d.setResizable(resize);
            show(d, new Button("OK"));
        }
        if (exercise) {
            later(() -> {
                verify("Swing", 3);
                verify("FrameResizable", 3);
                verify("FrameFixed", 2);
                verify("DialogResizable", 1);
                verify("DialogFixed", 1);
                action.doClick(0);
                check(activated == 1 && root.getJMenuBar() == swing, "Swing menu command");
                Frame f = frames[0];
                f.setResizable(false);
                verify(f.getTitle(), 2);
                f.setResizable(true);
                f.setTitle("Resized");
                f.setSize(620, 380);
                verify(f.getTitle(), 3);
                frames[1].setMenuBar(menu());
                check(layout("FrameFixed") == 2 && popup("FrameFixed",0) > 0, "late native menu");
                frames[1].setMenuBar(null);
                verify("FrameFixed", 2);
                dialogs[1].setVisible(false);
                dialogs[1].setVisible(true);
                verify("DialogFixed", 1);
                veto = dialogs[1];
                select(dialogs[1], 0, () -> {
                    check(vetoes == 1 && dialogs[1].isDisplayable() && frames[1].isDisplayable(), "child close veto");
                    select(root, 2, () -> {
                        check((root.getExtendedState() & Frame.MAXIMIZED_BOTH) == Frame.MAXIMIZED_BOTH, "maximized");
                        select(root, 2, () -> {
                            check(root.getExtendedState() == Frame.NORMAL, "restored");
                            // A still-visible owned dialog would take activation
                            // back from its owner on a non-interactive desktop.
                            dialogs[1].setVisible(false);
                            select(frames[1], 1, () -> {
                                check((frames[1].getExtendedState() & Frame.ICONIFIED) != 0, "minimized");
                                frames[1].setExtendedState(Frame.NORMAL);
                                dialogs[1].setVisible(true);
                                log.println("checks=" + checks + " failed=" + failed);
                            });
                        });
                    });
                });
            });
            return;
        }
        Frame menu = new Frame("Menu");
        menu.setName("Menu");
        menu.setMenuBar(menu());
        show(menu, new Button("Work"));
        Frame custom = new Frame("Custom");
        custom.setName("Custom");
        custom.setUndecorated(true);
        show(custom, new Button("Client"));
    }
    public static void main(String[] args) {
        if (args.length != 0) System.load(args[0]);
        if (args.length > 1 && args[1].equals("--independent")) EventQueue.invokeLater(FrameProbe::independent);
        else if (args.length > 1 && args[1].equals("--menus")) EventQueue.invokeLater(FrameProbe::menus);
        else EventQueue.invokeLater(() -> run(args.length != 0));
    }
}
