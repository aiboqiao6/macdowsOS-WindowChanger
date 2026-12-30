using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Security.Cryptography;
using System.Windows.Forms;

// All dialogs run on the fixture desktop. Never enumerate sites, open a
// trace, choose a file or submit user settings.
static partial class OwnedTemplates
{
    static void RunGroupFields(Form owner,Assembly editor)
    {
        const string ns="Microsoft.Tools.ServiceModel.ConfigurationEditor.UI.";
        var type=editor.GetType(ns+"WebConfigurationSelectionForm",true);
        using(var f=(Form)Activator.CreateInstance(type,true)) {
            const BindingFlags flags=BindingFlags.Instance|BindingFlags.NonPublic;
            f.Load-=(EventHandler)Delegate.CreateDelegate(typeof(EventHandler),f,type.GetMethod("WebConfigurationSelectionForm_Load",flags));
            var tree=f.Controls.OfType<GroupBox>().Single().Controls.OfType<TreeView>().Single();
            tree.AfterSelect-=(TreeViewEventHandler)Delegate.CreateDelegate(typeof(TreeViewEventHandler),f,type.GetMethod("treeViewDirs_AfterSelect",flags));
            tree.SelectedNode=tree.Nodes.Add("Sample");
            InspectGroup(owner,f);
        }
        using(var f=(Form)Activator.CreateInstance(editor.GetType(ns+"UtilityApplicationBrowserForm",true),true)) {
            f.Controls.OfType<GroupBox>().Single().Controls.OfType<TextBox>().Single().Text="Sample";
            InspectGroup(owner,f);
        }
        var path=Path.Combine(Path.GetDirectoryName(editor.Location),"SvcTraceViewer.exe");
        using(var input=File.OpenRead(path))
        using(var sha=SHA256.Create())
            if(BitConverter.ToString(sha.ComputeHash(input)).Replace("-","")!="D495351D66073922F036FA51CBF2314916BF6EEE7568855556E35CBB98FF35FB")
                throw new InvalidDataException("Unrecognized trace viewer");
        type=Assembly.LoadFrom(path).GetType("Microsoft.Tools.ServiceModel.TraceViewer.FileLoadingReport",true);
        using(var f=(Form)Activator.CreateInstance(type,true)) {
            f.Controls.OfType<GroupBox>().Single().Controls.OfType<ListView>().Single().Items.Add("Sample");
            InspectGroup(owner,f);
        }
        // The log viewer has no independent data-only constructor.
        using(var f=new Form {Text="Log",FormBorderStyle=FormBorderStyle.FixedSingle,MinimizeBox=false,MaximizeBox=false}) {
            var box=new GroupBox {Text="Messages",Anchor=AnchorStyles.Left|AnchorStyles.Top};
            box.Controls.Add(new RichTextBox {Text="Sample",ReadOnly=true,Dock=DockStyle.Fill});
            var close=new Button {Text="OK",DialogResult=DialogResult.OK,Dock=DockStyle.Bottom};
            f.Controls.AddRange(new Control[]{box,close});
            f.AcceptButton=close;
            InspectGroup(owner,f);
        }
    }

    static void InspectGroup(Form owner,Form f)
    {
        var group=f.Controls.OfType<GroupBox>().Single();
        f.Shown+=delegate {
            log.WriteLine("border={0} min={1} max={2} groupStyle={3:x} groupEx={4:x}",f.FormBorderStyle,
                f.MinimizeBox,f.MaximizeBox,GetWindowLongW(group.Handle,-16),GetWindowLongW(group.Handle,-20));
            foreach(Control c in group.Controls) {
                var name=new System.Text.StringBuilder(256);
                GetClassNameW(c.Handle,name,256);
                log.WriteLine("{0} {1} {2:x}",c.GetType().Name,name,GetWindowLongW(c.Handle,-16));
            }
        };
        Run(owner,f);
    }

    static bool GroupIntact(Form f)
    {
        var group=f.Controls.OfType<GroupBox>().Single();
        foreach(Control c in group.Controls) {
            var tree=c as TreeView;
            var list=c as ListView;
            if(tree!=null) return tree.SelectedNode!=null && tree.SelectedNode.Text=="Sample";
            if(list!=null) return list.Items.Count==1 && list.Items[0].Text=="Sample";
            if(c is TextBoxBase) return c.Text=="Sample";
        }
        return false;
    }
}
