package org.macdows.title;

import java.awt.Window;
import java.io.File;
import java.io.IOException;
import java.net.URI;
import java.net.URISyntaxException;
import java.nio.file.Files;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.jar.JarFile;

/** Peer notifications for Windows agent bundles with a matching companion. */
final class WindowPress {
    private static volatile boolean enabled;

    static synchronized boolean enable() {
        if (enabled) return true;
        try {
            String arch = System.getProperty("os.arch", "");
            if (!System.getProperty("os.name", "").startsWith("Windows") ||
                !("amd64".equalsIgnoreCase(arch) || "x86_64".equalsIgnoreCase(arch))) return false;
            java.security.CodeSource source = WindowPress.class.getProtectionDomain().getCodeSource();
            if (source == null || source.getLocation() == null) return false;
            URI uri = source.getLocation().toURI();
            if (!"file".equalsIgnoreCase(uri.getScheme()) || uri.getAuthority() != null) return false;
            File jar = new File(uri).getCanonicalFile();
            File dll = new File(jar.getParentFile(), "SwingWindowPress64.dll");
            if (!jar.isFile() || !dll.isFile() || dll.length() > 1_048_576) return false;
            try (JarFile app = new JarFile(jar)) {
                java.util.jar.Manifest manifest = app.getManifest();
                if (manifest == null) return false;
                String expected = manifest.getMainAttributes().getValue("Window-Press-SHA256");
                if (expected == null) return false;
                byte[] sha = MessageDigest.getInstance("SHA-256").digest(Files.readAllBytes(dll.toPath()));
                StringBuilder hex = new StringBuilder(64);
                for (byte b : sha) hex.append(Integer.toHexString((b & 255) | 256).substring(1));
                if (!expected.equalsIgnoreCase(hex.toString())) return false;
            }
            // JDK 8 may launch from bin/java.exe with its AWT libraries
            // under jre/bin. Resolve the running VM's own JAWT first.
            File jawt = new File(System.getProperty("java.home"), "bin/jawt.dll");
            if (!jawt.isAbsolute() || !jawt.isFile()) return false;
            System.load(jawt.getAbsolutePath());
            System.load(dll.getAbsolutePath());
            enabled = true;
        } catch (IOException | URISyntaxException | NoSuchAlgorithmException | SecurityException |
                 IllegalArgumentException | UnsatisfiedLinkError unavailable) {
            return false;
        }
        return true;
    }

    static boolean frame(Window target, boolean install) {
        return enabled && caption(target, target instanceof java.awt.Dialog, install);
    }
    private static native boolean caption(Window target, boolean dialog, boolean install);

    static long watch(Window target) { return enabled ? begin(target) : 0; }
    private static native long begin(Window target);
    static native boolean finish(long ticket);
    static native int activeCount();
    private WindowPress() {}
}
