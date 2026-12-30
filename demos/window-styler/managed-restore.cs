using System;
using System.Runtime.InteropServices;

namespace Macdows
{
    // Shared by the CLR and CoreCLR title adapters. All calls, including the
    // end of a nested layout transaction, run on the owning UI thread.
    internal sealed class ManagedRestore
    {
        const string LeaseKey = "Macdows.WindowStyler.OwnerLease.v1";
        const string OwnerKey = "Macdows.WindowStyler.Owner.v1";
        const int Ack = 0x4D414357;
        internal static readonly uint Queued = RegisterWindowMessage("Macdows.WindowStyler.QueuedDetach.v1");
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool SetProp(IntPtr hwnd, string name, IntPtr value);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr GetProp(IntPtr hwnd, string name);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr RemoveProp(IntPtr hwnd, string name);
        [DllImport("advapi32.dll")] static extern bool AllocateLocallyUniqueId(out long luid);

        readonly Action restore;
        IntPtr window, owner, token;
        bool pending;

        internal ManagedRestore(Action restore) { this.restore = restore; }

        internal bool Publish(IntPtr hwnd, IntPtr controller)
        {
            if (Queued == 0 || token != IntPtr.Zero || GetProp(hwnd, LeaseKey) != IntPtr.Zero ||
                controller == IntPtr.Zero || GetProp(hwnd, OwnerKey) != controller) return false;
            IntPtr next;
            do
            {
                long id;
                if (!AllocateLocallyUniqueId(out id)) return false;
                next = IntPtr.Size == 4 ? new IntPtr(unchecked((int)id)) : new IntPtr(id);
            } while (next == IntPtr.Zero);
            if (!SetProp(hwnd, LeaseKey, next)) return false;
            window = hwnd;
            owner = controller;
            token = next;
            return true;
        }

        // A managed owner can lose activation to a dialog long after launch.
        // Follow only this thread's direct transfer. The application still
        // owns activation, layout, and the lifetime of both windows.
        const string Ready = "WindowChanger.DwmPresentation.Ready.v1";
        const string Sent = "WindowChanger.DwmPresentation.Sent.v1";
        const string Desktop = "WindowChanger.DwmPresentation.Desktop.v1";
        [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
        [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
        [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr h, uint command);
        [DllImport("user32.dll")] static extern IntPtr GetActiveWindow();
        [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
        [DllImport("user32.dll")] static extern bool IsWindowEnabled(IntPtr h);
        [DllImport("user32.dll")] static extern bool IsIconic(IntPtr h);
        [DllImport("user32.dll", SetLastError = true)] static extern bool PostMessageW(IntPtr h, uint msg, IntPtr w, IntPtr l);
        [StructLayout(LayoutKind.Sequential)]
        struct FrameBounds { internal int Left, Top, Right, Bottom; }
        [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h, int key, out FrameBounds frame, int bytes);
        [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h, int key, out int value, int bytes);

        IntPtr DialogController(IntPtr child, out uint pid)
        {
            pid = 0;
            if (token == IntPtr.Zero || pending || child == IntPtr.Zero || child == window ||
                GetWindowThreadProcessId(child, out pid) != GetCurrentThreadId() ||
                GetWindow(child, 4 /* GW_OWNER */) != window ||
                GetProp(window, LeaseKey) != token || GetProp(window, OwnerKey) != owner ||
                GetProp(child, OwnerKey) != IntPtr.Zero || GetProp(child, LeaseKey) != IntPtr.Zero ||
                GetProp(child, "Macdows.WindowStyler.Request.v1") != IntPtr.Zero) return IntPtr.Zero;
            var controller = GetProp(owner, "Macdows.WindowStyler.Host.Parent.v2");
            if (controller == IntPtr.Zero) controller = owner;
            return GetProp(controller, Ready) == controller && GetProp(child, Sent) == IntPtr.Zero
                ? controller : IntPtr.Zero;
        }

        internal IntPtr DialogLease(IntPtr child)
        {
            uint pid;
            return DialogController(child, out pid) == IntPtr.Zero ? IntPtr.Zero : token;
        }

        // Run once after the child's SHOW layout. A changed lease, returned
        // focus or competing request cancels this hint. The controller makes
        // the normal framework and permission checks before applying a title.
        internal void PresentDialog(IntPtr child, IntPtr lease)
        {
            uint pid;
            if (lease == IntPtr.Zero || token != lease || GetActiveWindow() != child ||
                !IsWindowVisible(child) || !IsWindowEnabled(child) || IsIconic(child)) return;
            var controller = DialogController(child, out pid);
            if (controller == IntPtr.Zero) return;
            FrameBounds frame;
            int cloak;
            if (DwmGetWindowAttribute(child, 14 /* DWMWA_CLOAKED */, out cloak, 4) < 0 || cloak != 0 ||
                DwmGetWindowAttribute(child, 9 /* DWMWA_EXTENDED_FRAME_BOUNDS */, out frame, 16) < 0 ||
                frame.Right <= frame.Left || frame.Bottom <= frame.Top) return;
            var msg = RegisterWindowMessage("WindowChanger.DwmPresentation.v1");
            if (msg == 0 || !SetProp(child, Sent, controller)) return;
            var source = new IntPtr(unchecked((int)pid));
            if (PostMessageW(controller, msg, source, child)) return;
            if (Marshal.GetLastWin32Error() == 5 && GetProp(controller, Desktop) == controller)
            {
                msg = RegisterWindowMessage(Desktop);
                if (msg != 0 && PostMessageW(controller, msg, source, child)) return;
            }
            if (GetProp(child, Sent) == controller) RemoveProp(child, Sent);
        }

        internal void Unpublish()
        {
            if (token != IntPtr.Zero && GetProp(window, LeaseKey) == token)
                RemoveProp(window, LeaseKey);
            pending = false;
            token = window = owner = IntPtr.Zero;
        }

        // Untagged synchronous detach remains available to direct callers.
        // A delayed message must identify this exact attachment, even when
        // the same controller immediately reattaches to the same HWND.
        internal IntPtr Receive(bool queued, IntPtr sender, IntPtr identity, bool editing)
        {
            if (token == IntPtr.Zero || sender != owner || GetProp(window, OwnerKey) != owner ||
                GetProp(window, LeaseKey) != token || (identity != token && (queued || identity != IntPtr.Zero)))
                return IntPtr.Zero;
            if (!queued && editing) return new IntPtr(Ack + 1);
            Request(editing);
            return queued ? IntPtr.Zero : new IntPtr(Ack);
        }

        internal void Request(bool editing)
        {
            if (editing) pending = true;
            else restore();
        }

        internal void EndEdit()
        {
            if (!pending) return;
            pending = false;
            restore();
        }
    }
}
