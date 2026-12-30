// Compile with title-launch.cs and /main:TitleGroupTests. Only the fixture's
// own nonactivating forms receive synthetic adapter properties.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Windows.Forms;

static class TitleGroupTests {
    sealed class BackgroundForm : Form {
        protected override bool ShowWithoutActivation { get { return true; } }
    }
    [DllImport("user32",CharSet=CharSet.Unicode)]
    static extern bool SetProp(IntPtr h,string key,IntPtr value);
    [DllImport("user32",CharSet=CharSet.Unicode)]
    static extern IntPtr RemoveProp(IntPtr h,string key);
    static void Check(bool pass,string test) {
        if (!pass) throw new Exception(test);
        Console.WriteLine("PASS "+test);
    }
    const string Prefix="Macdows.WindowStyler.";
    static void Mark(Form form,string name,int value) {
        var key=Prefix+name+".v1";
        if (value==0) RemoveProp(form.Handle,key);
        else if (!SetProp(form.Handle,key,(IntPtr)value)) throw new Exception(key);
    }
    [STAThread] static int Main() {
        var path=Process.GetCurrentProcess().MainModule.FileName;
        var empty=new Dictionary<IntPtr,long>();
        var zero=IntPtr.Zero;
        using (var a=new BackgroundForm())
        using (var b=new BackgroundForm())
        using (var extra=new BackgroundForm()) {
            Check(TitleLaunch.CurrentFrames(path,true)==2,"no frames");
            a.Show(); b.Show(); Application.DoEvents();
            Func<IntPtr> choose=()=>TitleLaunch.ResolveFrame(path,zero,long.MaxValue,false,empty);
            Check(choose()==zero,"two unresolved background frames");
            var stamp=Process.GetCurrentProcess().StartTime.ToFileTimeUtc();
            var both=new Dictionary<IntPtr,long>{{a.Handle,stamp},{b.Handle,stamp}};
            var restored=new Dictionary<IntPtr,long>();
            Func<IntPtr> launched=()=>TitleLaunch.ResolveFrame(path,zero,long.MaxValue,false,empty,restored);
            Check(both.ContainsKey(launched()) && restored.Count==2 &&
                restored[a.Handle]==stamp && restored[b.Handle]==stamp,"two restored documents without focus");
            empty[a.Handle]=stamp;
            Check(launched()==b.Handle && restored.Count==0,"prior document excluded");
            empty.Clear();
            Check(TitleLaunch.ResolveFrame(path,zero,0,true,null,restored)==zero &&
                restored.Count==0,"shared host never grouped");
            a.Enabled=false;
            Check(launched()==zero && restored.Count==0,"disabled modal owner excluded");
            a.Enabled=true;
            extra.FormBorderStyle=FormBorderStyle.FixedDialog;
            extra.Show(); Application.DoEvents();
            Check(launched()==zero && restored.Count==0,"fixed prompt prevents grouping");
            extra.Hide();
            extra.FormBorderStyle=FormBorderStyle.Sizable;
            extra.Show(a); Application.DoEvents();
            Check(both.ContainsKey(launched()) && restored.Count==2 &&
                !restored.ContainsKey(extra.Handle),"owned popup never grouped");
            extra.Hide(); extra.Owner=null;
            extra.Show(); Application.DoEvents();
            Check(launched()!=zero && restored.Count==3,"third document included");
            extra.Hide();
            Check(both.ContainsKey(launched()) && restored.Count==2 &&
                !restored.ContainsKey(extra.Handle),"hidden document removed on recheck");
            var batch=TitleLaunch.BatchRequest(path,both);
            Check(batch!=null && batch.Split(' ').Length==3 && !batch.Contains(path),"consent has two identities only");
            var parts=batch.Split(' ');
            Check(TitleLaunch.ApplyBatch(new[]{"--apply-batch","path.exe"})==1,"no paths in consent");
            Check(TitleLaunch.ApplyBatch(new string[258])==1,"oversize group rejected");
            Check(TitleLaunch.ApplyBatch(new[]{parts[0],parts[1],parts[1]})==2,"duplicates rejected before work");
            var stale=parts[1].Split(',');
            stale[3]=(stamp-1).ToString();
            Check(TitleLaunch.ApplyBatch(new[]{parts[0],parts[2],String.Join(",",stale)})==2,"stale group rejected before work");
            stale=parts[1].Split(',');
            stale[2]="0";
            Check(TitleLaunch.ApplyBatch(new[]{parts[0],String.Join(",",stale)})==1,"thread required");
            Check(TitleLaunch.BatchRequest(path+".other",both)==null,"changed image rejected");
            Mark(a,"Adapter",1);
            Check(choose()==zero,"missing lease");
            Mark(a,"OwnerLease",1);
            Check(choose()==b.Handle,"one new unfinished sibling");
            Check(TitleLaunch.CurrentFrames(path,false)==2,"current preserves ambiguity");
            Check(TitleLaunch.ResolveFrame(path,zero,0,true,null)==zero,"strict host");
            Mark(b,"Adapter",1); Mark(b,"OwnerLease",1);
            Check(TitleLaunch.CurrentFrames(path,false)==0,"all bound current");
            Check(TitleLaunch.CurrentFrames(path,true)==0,"all bound group");
            Check(TitleLaunch.BatchRequest(path,both)==String.Empty,"bound group needs no consent");
            Check(TitleLaunch.ApplyBatch(parts)==0,"already applied during consent");
            extra.Show(); Application.DoEvents();
            Check(TitleLaunch.ApplyBatch(parts)==0,"late window excluded from consent");
            extra.Hide();
            b.Hide();
            Check(TitleLaunch.ApplyBatch(parts)==2,"hidden after consent");
            b.Show(); Application.DoEvents();
            Mark(b,"OriginalTitle",2);
            Check(TitleLaunch.CurrentFrames(path,false)==2,"restored original is pending");
            Mark(b,"OriginalTitle",0);
            extra.Show(a); Application.DoEvents();
            Check(TitleLaunch.CurrentFrames(path,true)==0,"owned popup excluded");
            extra.Hide(); b.Hide();
            Check(TitleLaunch.CurrentFrames(path,false)==0,"single frame");
            Check(TitleLaunch.CurrentFrames(path+".other",true)==2,"different image");
            foreach (var f in new Form[]{a,b}) {
                Mark(f,"Adapter",0); Mark(f,"OwnerLease",0);
            }
        }
        return 0;
    }
}
