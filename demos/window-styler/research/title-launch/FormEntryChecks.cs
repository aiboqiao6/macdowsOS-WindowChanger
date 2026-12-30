using System;
using System.Drawing;
using System.Diagnostics;
using System.Reflection;
using System.Windows.Forms;

internal static class FormEntryChecks {
    static MethodInfo probe;
    static void Check(bool ok,string text) {
        if (!ok) throw new InvalidOperationException(text);
        Console.WriteLine("PASS "+text);
    }
    static void Frame(Form f,bool allowed,string text) {
        int code=(int)probe.Invoke(null,new object[]{f.Handle+"|"+f.Handle+"|283"});
        Check((code==0x4d464d31)==allowed,text+" code="+code);
    }
    class DerivedPanel : Panel {}
    [STAThread] static int Main(string[] args) {
        Application.EnableVisualStyles();
        probe=Assembly.LoadFrom(args[0]).GetType("Macdows.WinFormsInline.Entry").GetMethod("ProbeWithFrame");
        using(var f=new Form{ClientSize=new Size(660,240),StartPosition=FormStartPosition.CenterScreen}){
            var group=new Panel{Bounds=new Rectangle(12,42,510,155)};
            f.Controls.Add(group);
            var button=new Button{Text="Action"};
            group.Controls.Add(button);
            f.Show();
            Application.DoEvents();
            Frame(f,true,"stock action panel");
            button.Visible=false;
            Frame(f,false,"hidden action");
            button.Visible=true;
            group.Controls.Add(new Label{Location=new Point(0,55)});
            group.Controls.Add(new TextBox{Location=new Point(90,55)});
            Frame(f,true,"panel with input");
            var custom=new ToolStrip{Name="PART_TitleBar"};
            group.Controls.Add(custom);
            Frame(f,false,"embedded title");
            custom.Dispose();
            group.Left=-1;
            Frame(f,false,"out of bounds");
            group.Left=12;
            f.Controls.Add(new Button());
            Frame(f,false,"extra sibling");
            f.Controls[1].Dispose();
            group.Dispose();
            var other=new DerivedPanel();
            f.Controls.Add(other);
            other.Controls.Add(new Button());
            Frame(f,false,"derived body");
            uint thread=TitleLaunch.FormThread(f.Handle,Process.GetCurrentProcess().Id);
            IntPtr body;
            Check(thread!=0 && !TitleLaunch.AwaitFormRow(f.Handle,thread,out body),"system frame without fill skips late header");
            other.Dispose();
            var fill=new TextBox{Dock=DockStyle.Fill,Multiline=true};
            f.Controls.Add(fill);
            Check(TitleLaunch.AwaitFormRow(f.Handle,thread,out body) && body==fill.Handle,"only full-client body");
            var side=new Panel{Dock=DockStyle.Right,Width=42};
            f.Controls.Add(side);
            IntPtr ignored;
            Check(!TitleLaunch.AwaitFormRow(f.Handle,thread,out ignored),"ignore side panel");
            side.Dispose();
            var bar=new Panel{Dock=DockStyle.Top,Height=42};
            f.Controls.Add(bar);
            Check(TitleLaunch.FormRow(f.Handle,thread)==bar.Handle && TitleLaunch.FormBody(f.Handle,thread,bar.Handle)==body,"original body under new row");
            Check(!TitleLaunch.AwaitFormRow(f.Handle,thread,out ignored),"existing row never waits");
            fill.Dock=DockStyle.None;
            fill.Top+=1;
            Check(TitleLaunch.FormBody(f.Handle,thread,bar.Handle)==IntPtr.Zero,"one pixel gap");
            fill.Dispose();
            var replacement=new TextBox{Multiline=true,Dock=DockStyle.Fill};
            f.Controls.Add(replacement);
            replacement.BringToFront();
            Check(TitleLaunch.FormBody(f.Handle,thread,bar.Handle)==replacement.Handle && replacement.Handle!=body,"body identity changes");
            Check(TitleLaunch.FormBody(f.Handle,thread+1,bar.Handle)==IntPtr.Zero,"foreign body thread");
        }
        using(var f=new Form{FormBorderStyle=FormBorderStyle.None,ClientSize=new Size(700,240)}){
            var panel=new Panel{Dock=DockStyle.Fill};
            f.Controls.Add(panel);f.Show();Application.DoEvents();
            var id=Process.GetCurrentProcess().Id;
            uint thread=TitleLaunch.FormThread(f.Handle,id);
            Check(thread!=0 && TitleLaunch.FormThread(f.Handle,id+1)==0,"owner identity");
            Check(TitleLaunch.FormRow(f.Handle,thread)==IntPtr.Zero,"full client is not a row");
            var bar=new ToolStrip{Dock=DockStyle.Bottom};
            f.Controls.Add(bar);
            Check(TitleLaunch.FormRow(f.Handle,thread)==IntPtr.Zero,"bottom bar");
            bar.Dock=DockStyle.Top;
            Check(TitleLaunch.FormRow(f.Handle,thread)==bar.Handle,"late top row");
            Check(TitleLaunch.FormRow(f.Handle,thread+1)==IntPtr.Zero,"wrong thread");
            bar.Visible=false;
            Check(TitleLaunch.FormRow(f.Handle,thread)==IntPtr.Zero,"hidden row");
            f.Enabled=false;
            Check(TitleLaunch.FormThread(f.Handle,id)==0,"disabled form");
        }
        return 0;
    }
}
