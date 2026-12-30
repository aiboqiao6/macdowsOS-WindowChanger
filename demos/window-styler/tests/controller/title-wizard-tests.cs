// Compile alongside title-launch.cs with /main:WizardTests.
// This fixture only creates its own native dialogs on the test desktop.
using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;

static class WizardTests {
    static readonly IntPtr Z=IntPtr.Zero;
    [DllImport("user32",CharSet=CharSet.Unicode)]
    static extern IntPtr CreateWindowEx(uint ex,string cls,string title,uint style,
        int x,int y,int width,int height,IntPtr parent,IntPtr menu,IntPtr instance,IntPtr data);
    [DllImport("user32")] static extern bool ShowWindow(IntPtr h,int cmd);
    [DllImport("user32")] static extern bool DestroyWindow(IntPtr h);
    [DllImport("user32")] static extern bool EnableWindow(IntPtr h,bool enable);
    static int checks;
    static void Check(bool value,string reason) {
        if (!value) throw new Exception(reason);
        ++checks;
    }
    static IntPtr Make(string cls,IntPtr owner,uint style) {
        var h=CreateWindowEx(0,cls,"",style,10,10,320,180,owner,Z,Z,Z);
        Check(h!=Z,"fixture creation");
        return h;
    }
    static int Main(string[] args) {
        try { return Run(args); }
        catch(Exception ex) { Console.Error.WriteLine(ex); return 1; }
    }
    const uint sheet=0x90c80080u;
    static int Run(string[] args) {
        var self=Process.GetCurrentProcess();
        var path=self.MainModule.FileName;
        var since=self.StartTime.ToUniversalTime().ToFileTimeUtc()-1;
        var h=Make("#32770",Z,sheet);
        Check(!TitleLaunch.WizardShape(h,self.Id),"empty");
        var page=Make("#32770",h,0x50000400u);
        Check(!TitleLaunch.WizardShape(h,self.Id),"no command");
        var button=Make("Button",h,0x50000000u);
        Check(TitleLaunch.WizardShape(h,self.Id),"one active page");
        if (args.Length!=0) {
            Console.WriteLine(h.ToInt64());
            Console.ReadLine();
            DestroyWindow(h);
            return 0;
        }
        Check(!TitleLaunch.WizardShape(h,self.Id+1),"wrong process");
        ShowWindow(button,0);
        Check(!TitleLaunch.WizardShape(h,self.Id),"hidden command");
        ShowWindow(button,4);
        EnableWindow(h,false);
        Check(!TitleLaunch.WizardShape(h,self.Id),"disabled");
        EnableWindow(h,true);
        var extra=Make("#32770",h,0x50000400u);
        Check(!TitleLaunch.WizardShape(h,self.Id),"two active pages");
        ShowWindow(extra,0);
        Check(TitleLaunch.WizardShape(h,self.Id),"inactive page ignored");
        ShowWindow(page,0);
        Check(!TitleLaunch.WizardShape(h,self.Id),"no active page");
        DestroyWindow(h);
        foreach(uint style in new uint[]{sheet|0x40000u,sheet|0x30000u,sheet&~0x80u,sheet&~0x80000u}) {
            h=Make("#32770",Z,style);
            Make("#32770",h,0x50000400u);
            Make("Button",h,0x50000000u);
            Check(!TitleLaunch.WizardShape(h,self.Id),"frame guard "+style);
            DestroyWindow(h);
        }
        Check(TitleLaunch.WizardParent(self,path,since),"process identity");
        Check(!TitleLaunch.WizardParent(self,path+"x",since),"wrong executable");
        Check(!TitleLaunch.WizardParent(self,path,since+2),"older process");
        Check(!TitleLaunch.WizardParent(self,"aumid:test",since),"packaged entry");
        Check(!TitleLaunch.WizardParent(null,path,since),"no process");
        var start=new ProcessStartInfo(path,"child") {UseShellExecute=false,RedirectStandardOutput=true,RedirectStandardInput=true};
        long born;
        using(var a=Process.Start(start)) {
            try {
                var first=new IntPtr(long.Parse(a.StandardOutput.ReadLine()));
                Check(TitleLaunch.Wizard(self,path,since,out born)==first &&
                    born==a.StartTime.ToUniversalTime().ToFileTimeUtc(),"direct child");
                Check(TitleLaunch.Wizard(self,Path.Combine(Path.GetDirectoryName(path),"sub","file.exe"),since,out born)==Z,"other directory");
                using(var b=Process.Start(start)) {
                    try {
                        Check(long.Parse(b.StandardOutput.ReadLine())!=0,"second child");
                        Check(TitleLaunch.Wizard(self,path,since,out born)==Z && born==0,"ambiguous pair");
                        Check(TitleLaunch.Wizard(a,path,since,out born)==Z,"unrelated sibling");
                    } finally { b.StandardInput.Close(); b.WaitForExit(2000); }
                }
                Check(TitleLaunch.Wizard(self,path,since,out born)==first,"unique after exit");
            } finally { a.StandardInput.Close(); a.WaitForExit(2000); }
        }
        Check(TitleLaunch.Wizard(self,path,since,out born)==Z,"no stale match");
        Console.WriteLine("PASS wizard shape, identity, timing, parent, directory and ambiguity, "+checks+" checks");
        return 0;
    }
}
