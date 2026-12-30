using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

namespace Macdows.WpfInline
{
    // Shared by the framework and PlatformUI adapters. No window or visual
    // is retained by the object that can escape into a client-side cache.
    internal sealed class NativeCaptionAccess
    {
        // Windows can still construct an actionable MSAA title bar from
        // WS_CAPTION after WindowChrome has removed the glass buttons.
        // Expose only an inactive leaf for that object. Keep OBJID_SYSMENU,
        // the window provider and the real WPF client tree unchanged.
#if STYLER_NULLABLE_ANNOTATIONS
        // MSAA exposes missing properties as null, including BSTR out values.
#pragma warning disable CS8603, CS8625
#endif
        [ComVisible(true), ClassInterface(ClassInterfaceType.None)]
        sealed class HiddenTitle : Accessibility.IAccessible
        {
            public object accParent { get { return null; } }
            public int accChildCount { get { return 0; } }
            public object accFocus { get { return null; } }
            public object accSelection { get { return null; } }
            public object get_accChild(object id) { return null; }
            public string get_accName(object id) { return null; }
            public string get_accValue(object id) { return null; }
            public string get_accDescription(object id) { return null; }
            public object get_accRole(object id) { return 1; } // ROLE_SYSTEM_TITLEBAR
            public object get_accState(object id) { return 0x8001; } // INVISIBLE | UNAVAILABLE
            public string get_accHelp(object id) { return null; }
            public int get_accHelpTopic(out string file, object id) { file = null; return -1; }
            public string get_accKeyboardShortcut(object id) { return null; }
            public string get_accDefaultAction(object id) { return null; }
            public void accSelect(int flags, object id) { throw new NotSupportedException(); }
            public void accLocation(out int x, out int y, out int width, out int height, object id)
            { x = y = width = height = 0; }
            public object accNavigate(int direction, object id) { return null; }
            public object accHitTest(int x, int y) { return null; }
            public void accDoDefaultAction(object id) { throw new NotSupportedException(); }
            public void set_accName(object id, string value) { throw new NotSupportedException(); }
            public void set_accValue(object id, string value) { throw new NotSupportedException(); }
        }

#if STYLER_NULLABLE_ANNOTATIONS
#pragma warning restore CS8603, CS8625
#endif
        [DllImport("oleacc.dll")]
        static extern IntPtr LresultFromObject(ref Guid iid, IntPtr wParam,
            [MarshalAs(UnmanagedType.Interface)] Accessibility.IAccessible accessible);

        [DllImport("user32.dll", EntryPoint = "GetWindowLongW")]
        static extern int GetWindowLong(IntPtr hwnd, int index);
        [DllImport("user32.dll", EntryPoint = "SetWindowLongW")]
        static extern int SetWindowLong(IntPtr hwnd, int index, int value);

#if STYLER_NULLABLE_ANNOTATIONS
        HiddenTitle? hidden;
#else
        HiddenTitle hidden;
#endif
        const int StyleIndex = -16, BorderStyle = 0x00800000, DialogFrame = 0x00400000, ChildStyle = 0x40000000;
        // A borderless interval relinquishes the saved bit. The mounted
        // layout still owns any later caption until it explicitly detaches.
        IntPtr guardedWindow;
        bool retiredDialogFrame;
        // Only the Forms adapter opts into a verified MDI document. Other
        // users must never retire the caption of a child HWND.
        internal bool MdiChild { get; set; }
        bool MatchesFrame(int style)
        {
            return (style & (BorderStyle | ChildStyle)) == (BorderStyle | (MdiChild ? ChildStyle : 0));
        }
        internal bool RetiredFrame { get { return retiredDialogFrame && guardedWindow != IntPtr.Zero; } }

        // PlatformUI completes the caption in its own HwndSource hook, even
        // on unrelated style changes. Let every host hook run, then filter
        // the final STYLESTRUCT before Windows commits it. WM_STYLECHANGED
        // is too late: observers have already seen an actionable title.
        delegate IntPtr WindowProc(IntPtr hwnd, uint message, IntPtr w, IntPtr l, UIntPtr id, UIntPtr data);
        [DllImport("comctl32.dll", ExactSpelling = true)]
        static extern bool SetWindowSubclass(IntPtr hwnd, WindowProc proc, UIntPtr id, UIntPtr data);
        [DllImport("comctl32.dll", ExactSpelling = true)]
        static extern bool RemoveWindowSubclass(IntPtr hwnd, WindowProc proc, UIntPtr id);
        [DllImport("comctl32.dll", ExactSpelling = true)]
        static extern IntPtr DefSubclassProc(IntPtr hwnd, uint message, IntPtr w, IntPtr l);

        [StructLayout(LayoutKind.Sequential)]
        struct FrameRect { internal int Left, Top, Right, Bottom; }
        [DllImport("user32.dll")] static extern bool IsZoomed(IntPtr hwnd);
        [DllImport("user32.dll")] static extern IntPtr DefWindowProcW(IntPtr hwnd, uint message, IntPtr w, ref FrameRect rect);
        // Mirror the native readback cache. The host owns the visible border.
        const string BorderKey = "Macdows.WindowStyler.Caption.Border.v1";
        const string HostBorderKey = "WindowChanger.Host.BorderColor.v1";
        const int BorderColor = 34, DefaultColor = -1, NoColor = -2;
        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        static extern IntPtr GetProp(IntPtr hwnd, string key);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        static extern bool SetProp(IntPtr hwnd, string key, IntPtr value);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        static extern IntPtr RemoveProp(IntPtr hwnd, string key);
        [DllImport("dwmapi.dll")]
        static extern int DwmGetWindowAttribute(IntPtr hwnd, int attribute, out int value, int bytes);
        [DllImport("dwmapi.dll")]
        static extern int DwmSetWindowAttribute(IntPtr hwnd, int attribute, ref int value, int bytes);
        [DllImport("dwmapi.dll")]
        static extern bool DwmDefWindowProc(IntPtr hwnd, uint message, IntPtr w, IntPtr l, out IntPtr result);
        bool borderHeld, rounded, writing;
        void UpdateBorder(IntPtr hwnd, bool mounted, bool refresh)
        {
            if (MdiChild || writing || (mounted ? borderHeld : !borderHeld && !rounded)) return;
            writing = true;
            try
            {
                const int cornerPreference = 33, thickFrame = 0x40000;
                int current;
                if (mounted != rounded && (!mounted ||
                    (GetWindowLong(hwnd, StyleIndex) & (ChildStyle | BorderStyle | DialogFrame | thickFrame)) ==
                    (BorderStyle | thickFrame)) &&
                    DwmGetWindowAttribute(hwnd, cornerPreference, out current, sizeof(int)) >= 0 &&
                    current == (mounted ? 0 : 2))
                {
                    int next = mounted ? 2 : 0;
                    int hr = DwmSetWindowAttribute(hwnd, cornerPreference, ref next, sizeof(int));
                    rounded = mounted && hr >= 0;
                }
                if (!mounted)
                {
                    rounded = false;
                    if (borderHeld) RemoveProp(hwnd, BorderKey);
                    borderHeld = false;
                    return;
                }
                if (GetProp(hwnd, BorderKey) != IntPtr.Zero) return;
                int result = DwmGetWindowAttribute(hwnd, BorderColor, out current, sizeof(int));
                long encoded = 0;
                if (result == unchecked((int)0x80070057))
                {
                    current = DefaultColor;
                    encoded = GetProp(hwnd, HostBorderKey).ToInt64();
                }
                else if (result < 0) return;
                if (encoded <= 0 || encoded > 0x1000002)
                    encoded = current == DefaultColor ? 0x1000002 : current == NoColor ? 0x1000001 : current + 1;
                borderHeld = SetProp(hwnd, BorderKey, new IntPtr(encoded));
            }
            finally { writing = false; }
        }
        // A framework may assign the same nonclient codes to replacement
        // controls. Only the live visual under this message can claim one.
#if STYLER_NULLABLE_ANNOTATIONS
        internal Func<int, IntPtr, bool>? OwnsCaptionHit { get; set; }
#else
        internal Func<int, IntPtr, bool> OwnsCaptionHit { get; set; }
#endif
        bool Replacement(long hit, IntPtr point)
        {
            var owns = OwnsCaptionHit;
            if (owns == null || !Button(hit)) return false;
            try { return owns((int)hit, point); }
            catch (InvalidOperationException) { return false; }
            catch (ArgumentException) { return false; }
        }
        static bool Button(long hit) { return hit == 8 || hit == 9 || hit == 20; }
        bool customChrome, clientTitle, paintingClient;
        [StructLayout(LayoutKind.Sequential)]
        struct ClientPoint { internal int X, Y; }
        [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr hwnd, out FrameRect bounds);
        [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr hwnd, ref ClientPoint origin);
        static bool ClientOwnsTop(IntPtr hwnd)
        {
            FrameRect bounds;
            var origin = new ClientPoint();
            return GetWindowRect(hwnd, out bounds) && ClientToScreen(hwnd, ref origin) &&
                   bounds.Bottom > bounds.Top && origin.Y == bounds.Top;
        }
        static readonly WindowProc frameProc = FilterFrame;
#if STYLER_NULLABLE_ANNOTATIONS
        [ThreadStatic] static Dictionary<IntPtr, NativeCaptionAccess>? frames;
#else
        [ThreadStatic] static Dictionary<IntPtr, NativeCaptionAccess> frames;
#endif
        internal bool WatchingFrame { get; private set; }

        internal bool WatchFrame(IntPtr hwnd, bool custom, bool paintsTitle = false)
        {
            clientTitle = paintsTitle;
            if (WatchingFrame)
            {
                customChrome = custom;
                return true;
            }
            if (frames == null) frames = new Dictionary<IntPtr, NativeCaptionAccess>();
            if (frames.ContainsKey(hwnd) || !SetWindowSubclass(hwnd, frameProc, UIntPtr.Zero, UIntPtr.Zero))
                return false;
            frames.Add(hwnd, this);
            customChrome = custom;
            WatchingFrame = true;
            if (RetiredFrame && hwnd == guardedWindow) UpdateBorder(hwnd, true, true);
            return true;
        }

        internal void UnwatchFrame(IntPtr hwnd)
        {
            if (!WatchingFrame || frames == null) return;
            WatchingFrame = false;
            UpdateBorder(hwnd, false, false);
            frames.Remove(hwnd);
            RemoveWindowSubclass(hwnd, frameProc, UIntPtr.Zero);
        }

        // WinForms already routes the HWND through NativeWindow. Keep the
        // same input and DWM policy without installing a second subclass.
        static bool RefreshMessage(uint message)
        {
            return message == 0x0006 || message == 0x001A || message == 0x031A ||
                   message == 0x031E || message == 0x031F || message == 0x0320;
        }
        static bool CaptionMessage(uint message)
        {
            return RefreshMessage(message) || message == 0x0084 || message == 0x033F ||
                   (message >= 0x00A0 && message <= 0x00AD) || message == 0x02A0 ||
                   (message >= 0x0241 && message <= 0x0243);
        }
        internal bool RetiredInput(uint message, IntPtr w, out IntPtr reply)
        {
            reply = IntPtr.Zero;
            if (!RetiredFrame || MdiChild) return false;
            if ((message >= 0x00A0 && message <= 0x00A9) || message == 0x02A0) return Button(w.ToInt64());
            if (message >= 0x0241 && message <= 0x0243) return Button((w.ToInt64() >> 16) & 0xffff);
            if (message < 0x00AB || message > 0x00AD || !Button(w.ToInt64() & 0xffff)) return false;
            reply = new IntPtr(1);
            return true;
        }
        internal void SyncBorder(IntPtr target)
        {
            if (target == guardedWindow) UpdateBorder(target, RetiredFrame, false);
        }
        internal IntPtr AfterCaption(IntPtr target, uint message, IntPtr w, IntPtr l, IntPtr result)
        {
            if (MdiChild || !RetiredFrame || target != guardedWindow) return result;
            if (RefreshMessage(message)) UpdateBorder(target, true, true);
            if (message == 0x0084)
            {
                IntPtr dwmHit;
                if (Replacement(result.ToInt64(), l)) return result;
                if (Button(result.ToInt64()) || (result == IntPtr.Zero &&
                    DwmDefWindowProc(target, message, w, l, out dwmHit) && Button(dwmHit.ToInt64())))
                    return new IntPtr(2); // HTCAPTION
            }
            else if (message == 0x033F && l != IntPtr.Zero && Marshal.ReadInt32(l) == 140)
            {
                // TITLEBARINFOEX consists of a DWORD, a RECT, six DWORDs
                // and six RECTs on both architectures. Preserve Help.
                for (int role = 2; role <= 5; ++role)
                {
                    if (role == 4) continue;
                    Marshal.WriteInt32(l, 20 + role * 4, 0x8001);
                    Marshal.StructureToPtr(default(FrameRect), IntPtr.Add(l, 44 + role * 16), false);
                }
            }
            return result;
        }

        static IntPtr FilterFrame(IntPtr target, uint message, IntPtr w, IntPtr l, UIntPtr id, UIntPtr data)
        {
#if STYLER_NULLABLE_ANNOTATIONS
            NativeCaptionAccess? lease;
#else
            NativeCaptionAccess lease;
#endif
            bool limits = message == 0x0024; // WM_GETMINMAXINFO
            bool client = message == 0x0083; // WM_NCCALCSIZE
            bool changing = message == 0x007C && w == new IntPtr(StyleIndex);
            bool changed = message == 0x007D && w == new IntPtr(StyleIndex);
            bool caption = CaptionMessage(message);
            bool printing = message == 0x0317 && w != IntPtr.Zero && (l.ToInt64() & 2) != 0; // WM_PRINT, PRF_NONCLIENT
            bool paint = message == 0x000F; // WM_PAINT
            bool fullBorder = message == 0x0085 && w == new IntPtr(1); // WM_NCPAINT
            bool destroy = message == 0x0082;
            bool layout = (client || limits || changing) && l != IntPtr.Zero;
            if (!(layout || changed || caption || printing || paint || fullBorder || destroy) ||
                frames == null || !frames.TryGetValue(target, out lease))
                return DefSubclassProc(target, message, w, l);
            if (destroy)
            {
                if (lease.borderHeld) RemoveProp(target, BorderKey);
                lease.borderHeld = lease.rounded = false;
                lease.UnwatchFrame(target);
                return DefSubclassProc(target, message, w, l);
            }
            bool retired = lease.RetiredFrame && !lease.MdiChild;
            // USER32 otherwise synthesizes a classic caption over the WPF
            // title during full-content capture. Keep client, child, owned
            // and erase requests intact. Never rewrite a host's own frame.
            if (retired && lease.clientTitle && lease.guardedWindow == target)
            {
                if (printing)
                    return DefSubclassProc(target, message, w, new IntPtr(l.ToInt64() & ~2L));
                // Full-content capture can enter BeginPaint directly and
                // request a complete classic frame inside WM_PAINT. The WPF
                // client already paints all the way to the physical top.
                // Preserve normal border invalidations and partial regions.
                if (fullBorder && lease.paintingClient && ClientOwnsTop(target))
                    return IntPtr.Zero;
                if (paint && !lease.paintingClient)
                {
                    lease.paintingClient = true;
                    try { return DefSubclassProc(target, message, w, l); }
                    finally { lease.paintingClient = false; }
                }
            }
            IntPtr reply;
            if (lease.RetiredInput(message, w, out reply) &&
                !((message >= 0x00A0 && message <= 0x00A9 || message == 0x02A0) &&
                  lease.Replacement(w.ToInt64(), l))) return reply;
            bool maximized = client && lease.customChrome && lease.RetiredFrame && IsZoomed(target);
            var outer = maximized ? Marshal.PtrToStructure<FrameRect>(l) : default(FrameRect);
            var result = DefSubclassProc(target, message, w, l);
            // A host observer can detach or close the window synchronously.
            if (lease.WatchingFrame && lease.guardedWindow == target)
            {
                if (changed) lease.SyncBorder(target);
                else if (caption && retired) result = lease.AfterCaption(target, message, w, l, result);
                else if (limits) lease.PreserveWorkArea(l);
                else if (changing) lease.GuardRefresh(w, l);
                else if (maximized && lease.RetiredFrame && Marshal.ReadInt32(l, 4) < outer.Top)
                {
                    // CustomChromeWindow subtracts the system title even when
                    // USER32 no longer supplied it. Keep its other three edges.
                    // Ask USER32 for the current captionless client top directly.
                    DefWindowProcW(target, message, IntPtr.Zero, ref outer);
                    Marshal.WriteInt32(l, 4, outer.Top);
                }
            }
            return result;
        }

        // The .NET client-side provider reads GetTitleBarInfo directly,
        // bypassing the window's MSAA object. Never disable system commands.
        internal void Sync(IntPtr hwnd, bool mounted)
        {
            guardedWindow = mounted ? hwnd : IntPtr.Zero;
            if (!mounted) UpdateBorder(hwnd, false, false);
            if (!mounted && !retiredDialogFrame) return;
            int style = GetWindowLong(hwnd, StyleIndex);
            bool framed = MatchesFrame(style);
            if (mounted && framed && (GetWindowLong(hwnd, -20) & 0x400) == 0)
            {
                if ((style & DialogFrame) == 0) return;
                retiredDialogFrame = true;
                if (SetWindowLong(hwnd, StyleIndex, style & ~DialogFrame) == 0 ||
                    (GetWindowLong(hwnd, StyleIndex) & DialogFrame) != 0)
                    throw new InvalidOperationException("Cannot retire the native caption");
            }
            else if (retiredDialogFrame)
            {
                retiredDialogFrame = false;
                if (framed && (style & DialogFrame) == 0)
                    SetWindowLong(hwnd, StyleIndex, style | DialogFrame);
            }
        }

        [StructLayout(LayoutKind.Sequential)]
        struct Rect { public int Left, Top, Right, Bottom; }
        [StructLayout(LayoutKind.Sequential)]
        struct MonitorInfo { public int Size; public Rect Bounds, Work; public uint Flags; }
        [DllImport("user32.dll")] static extern IntPtr MonitorFromWindow(IntPtr hwnd, uint flags);
        [DllImport("user32.dll")] static extern bool GetMonitorInfoW(IntPtr monitor, ref MonitorInfo info);
        [DllImport("user32.dll")] static extern int GetSystemMetrics(int index);

        // Without WS_CAPTION, USER32 no longer trims the default maximized
        // frame to the work area after WM_GETMINMAXINFO. Leave custom maxima,
        // borderless/full-screen windows and tracking limits to the host.
        internal void PreserveWorkArea(IntPtr limits)
        {
            if (!RetiredFrame || limits == IntPtr.Zero) return;
            // A framed popup can be a floating document. USER32 applies
            // the work area when the original caption has a maximize box.
            const int MaximizeBox = 0x00010000;
            int style = GetWindowLong(guardedWindow, StyleIndex);
            if ((style & (ChildStyle | BorderStyle | DialogFrame | MaximizeBox)) !=
                (BorderStyle | MaximizeBox)) return;
            var monitor = MonitorFromWindow(guardedWindow, 2 /* MONITOR_DEFAULTTONEAREST */);
            var info = new MonitorInfo { Size = Marshal.SizeOf(typeof(MonitorInfo)) };
            if (monitor == IntPtr.Zero || !GetMonitorInfoW(monitor, ref info)) return;
            // MINMAXINFO contains the default maximum and its resize-frame
            // offset. Windows can supply primary-display values on a secondary.
            int width = Marshal.ReadInt32(limits, 8), height = Marshal.ReadInt32(limits, 12);
            int x = Marshal.ReadInt32(limits, 16), y = Marshal.ReadInt32(limits, 20);
            if (x > 0 || y > 0) return;
            int screenWidth = width + 2 * x, screenHeight = height + 2 * y;
            if ((screenWidth != info.Bounds.Right - info.Bounds.Left ||
                 screenHeight != info.Bounds.Bottom - info.Bounds.Top) &&
                (screenWidth != GetSystemMetrics(0) || screenHeight != GetSystemMetrics(1))) return;
            int left = info.Work.Left - info.Bounds.Left, top = info.Work.Top - info.Bounds.Top;
            int right = info.Bounds.Right - info.Work.Right, bottom = info.Bounds.Bottom - info.Work.Bottom;
            if (left == 0 && top == 0 && right == 0 && bottom == 0) return;
            Marshal.WriteInt32(limits, 8, info.Work.Right - info.Work.Left - 2 * x);
            Marshal.WriteInt32(limits, 12, info.Work.Bottom - info.Work.Top - 2 * y);
            Marshal.WriteInt32(limits, 16, x + left);
            Marshal.WriteInt32(limits, 20, y + top);
        }

        internal void GuardRefresh(IntPtr w, IntPtr l)
        {
            if (guardedWindow != IntPtr.Zero && w == new IntPtr(StyleIndex) &&
                l != IntPtr.Zero) // WM_STYLECHANGING, STYLESTRUCT.styleNew
            {
                int style = Marshal.ReadInt32(l, sizeof(int));
                if (!MatchesFrame(style)) retiredDialogFrame = false;
                else if ((style & DialogFrame) != 0)
                {
                    retiredDialogFrame = (GetWindowLong(guardedWindow, -20) & 0x400) == 0;
                    if (retiredDialogFrame) Marshal.WriteInt32(l, sizeof(int), style & ~DialogFrame);
                }
            }
        }

        internal IntPtr Respond(IntPtr hwnd, IntPtr wParam)
        {
            if ((GetWindowLong(hwnd, -20) & 0x400) != 0) return IntPtr.Zero; // WS_EX_CONTEXTHELP
            if (hidden == null) hidden = new HiddenTitle();
            Guid iid = typeof(Accessibility.IAccessible).GUID;
            return LresultFromObject(ref iid, wParam, hidden);
        }
    }
}
