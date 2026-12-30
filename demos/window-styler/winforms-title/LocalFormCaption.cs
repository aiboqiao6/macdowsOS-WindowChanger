using System;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace WindowChanger
{
    // Call from the form's UI thread once its visible body has been laid out.
    // No message filter, background task or controller registration.
    public static class LocalFormCaption
    {
        const DllImportSearchPath Libraries = DllImportSearchPath.AssemblyDirectory |
                                              DllImportSearchPath.System32;
        [DefaultDllImportSearchPaths(Libraries)]
        [DllImport("WindowCaptionHost64.dll", EntryPoint = "CaptionUseForm", ExactSpelling = true)]
        static extern bool Set64(IntPtr window, bool attach);

        [DefaultDllImportSearchPaths(Libraries)]
        [DllImport("WindowCaptionHost32.dll", EntryPoint = "_CaptionUseForm@8", ExactSpelling = true)]
        static extern bool Set32(IntPtr window, bool attach);

        public static bool TryApply(Form form) { return Change(form, true); }
        public static bool TryRestore(Form form) { return Change(form, false); }

        static bool Change(Form form, bool attach)
        {
            if (form == null || !form.IsHandleCreated || form.InvokeRequired || form.IsDisposed ||
                form.Disposing || !form.TopLevel)
                return false;
            if (attach && (!form.Visible || form.WindowState == FormWindowState.Minimized ||
                           form.FormBorderStyle == FormBorderStyle.None || !form.ControlBox ||
                           form.IsMdiContainer || form.IsMdiChild))
                return false;
            try
            {
                return IntPtr.Size == 8 ? Set64(form.Handle, attach) : Set32(form.Handle, attach);
            }
            catch (DllNotFoundException) { return false; }
            catch (EntryPointNotFoundException) { return false; }
            catch (BadImageFormatException) { return false; }
        }
    }
}
