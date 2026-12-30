// Read designer declarations and window lifetimes from local Forms assemblies.
// No assembly loading, designer execution, or application text in the output.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

namespace WindowChanger.Inventory;

public static class OwnedForms
{
    static (string type,string name) Member(MetadataReader meta, FormsLayout.Instruction i)
    {
        if (i.Op != OpCodes.Call && i.Op != OpCodes.Callvirt && i.Op != OpCodes.Newobj) return ("","");
        var token=MetadataTokens.EntityHandle(i.Value);
        if (token.Kind==HandleKind.MethodDefinition)
        {
            var m=meta.GetMethodDefinition((MethodDefinitionHandle)token);
            return (FormsLayout.TypeName(meta,m.GetDeclaringType()),meta.GetString(m.Name));
        }
        if (token.Kind!=HandleKind.MemberReference) return ("","");
        var other=meta.GetMemberReference((MemberReferenceHandle)token);
        return (FormsLayout.TypeName(meta,other.Parent),meta.GetString(other.Name));
    }

    static string Field(MetadataReader meta, FormsLayout.Instruction i)
    {
        if (i.Op!=OpCodes.Ldfld && i.Op!=OpCodes.Ldsfld && i.Op!=OpCodes.Stfld && i.Op!=OpCodes.Stsfld) return "";
        var handle=MetadataTokens.EntityHandle(i.Value);
        return handle.Kind==HandleKind.FieldDefinition ?
            meta.GetString(meta.GetFieldDefinition((FieldDefinitionHandle)handle).Name) : "";
    }
    // Include callers outside the form itself, e.g. a main form changing
    // the frame of a splash screen through a generated VB property.
    public static object FrameChanges(string path)
    {
        var forms=FormsLayout.Inspect(path);
        var candidates=forms.Where(f=>f.Borders.Contains(0)).Select(f=>f.Name).ToHashSet();
        var changes=new List<object>();
        var uses=new List<object>();
        using var input=File.OpenRead(path);
        using var pe=new PEReader(input);
        var meta=pe.GetMetadataReader();
        int methods=0;
        foreach (var t in meta.TypeDefinitions)
        {
            var def=meta.GetTypeDefinition(t);
            string owner=meta.GetString(def.Name);
            foreach (var h in def.GetMethods())
            {
                var m=meta.GetMethodDefinition(h);
                string method=meta.GetString(m.Name);
                bool candidate=candidates.Contains(owner);
                if (candidate && method is "WndProc" or "OnPaint" or "OnMouseDown" or "OnMouseMove" or "CreateParams" or "get_CreateParams")
                    uses.Add(new {owner,method,operation="override candidate"});
                if (m.RelativeVirtualAddress==0) continue;
                var body=pe.GetMethodBody(m.RelativeVirtualAddress);
                if (body.Size>2*1024*1024) throw new InvalidDataException("Oversized method");
                var il=FormsLayout.Instructions(body.GetILReader());
                ++methods;
                for (int i=0;i<il.Count;++i)
                {
                    var (type,name)=Member(meta,il[i]);
                    if (name.Length==0) continue;
                    if (candidates.Contains(type) && il[i].Op==OpCodes.Newobj)
                        uses.Add(new {owner,method,operation="new",type});
                    if (!type.StartsWith("System.Windows.Forms.",StringComparison.Ordinal)) continue;
                    if (candidate && name is "set_AcceptButton" or "set_CancelButton" or "Close" or "add_MouseDown" or
                        "add_MouseMove" or "add_Paint" or "add_Click" or "set_TopLevel" or "set_ShowInTaskbar")
                        uses.Add(new {owner,method,operation=name,field=i>0?Field(meta,il[i-1]):""});
                    if (name is not ("set_FormBorderStyle" or "set_ControlBox" or "set_HelpButton")) continue;
                    var arg=i>0?il[i-1]:default;
                    int? value=arg.Op.Value>=OpCodes.Ldc_I4_0.Value && arg.Op.Value<=OpCodes.Ldc_I4_8.Value
                        ? arg.Op.Value-OpCodes.Ldc_I4_0.Value
                        : arg.Op==OpCodes.Ldc_I4 || arg.Op==OpCodes.Ldc_I4_S ? arg.Value : null;
                    var receiver=i>=2?il[i-2]:default;
                    var source=receiver.Op==OpCodes.Ldarg_0 && !m.Attributes.HasFlag(System.Reflection.MethodAttributes.Static)
                        ? "this" : Member(meta,receiver).name;
                    if (source=="") source=Field(meta,receiver);
                    changes.Add(new {owner,method,name,value,source});
                }
            }
        }
        return new {methods,changes,uses};
    }

    // Include factory code and callers outside Form subclasses. A menu
    // type reference alone does not establish MDI or an attached menu.
    public static object[] MenuCalls(string path)
    {
        var calls = new List<object>();
        using var input = File.OpenRead(path);
        using var pe = new PEReader(input);
        var meta = pe.GetMetadataReader();
        foreach (var t in meta.TypeDefinitions)
        {
            var def = meta.GetTypeDefinition(t);
            foreach (var h in def.GetMethods())
            {
                var m = meta.GetMethodDefinition(h);
                if (m.RelativeVirtualAddress == 0 ||
                    (m.ImplAttributes & System.Reflection.MethodImplAttributes.CodeTypeMask) !=
                        System.Reflection.MethodImplAttributes.IL) continue;
                var body = pe.GetMethodBody(m.RelativeVirtualAddress);
                if (body.Size > 2*1024*1024) throw new InvalidDataException("Oversized method");
                var il = FormsLayout.Instructions(body.GetILReader());
                for (int i=0; i<il.Count; ++i)
                {
                    var (type,name) = Member(meta,il[i]);
                    if (!(type == "System.Windows.Forms.Form" && name is
                            "set_Menu" or "set_MainMenuStrip" or "set_MdiParent" or "set_IsMdiContainer") &&
                        !(name == ".ctor" && type is "System.Windows.Forms.MainMenu" or "System.Windows.Forms.MdiClient") &&
                        !(type == "System.Windows.Forms.MenuItem" && name == "set_MdiList") &&
                        !(type == "System.Windows.Forms.MenuStrip" && name == "set_MdiWindowListItem")) continue;
                    var op = i == 0 ? default : il[i-1].Op;
                    var value = op == OpCodes.Ldnull ? "null" :
                        name != "set_IsMdiContainer" && name != "set_MdiList" ? "" :
                        op == OpCodes.Ldc_I4_1 ? "true" : op == OpCodes.Ldc_I4_0 ? "false" : "dynamic";
                    calls.Add(new { owner=meta.GetString(def.Name), method=meta.GetString(m.Name), type, name, value });
                }
            }
        }
        return calls.ToArray();
    }

    public static object Inspect(string path)
    {
        var forms=FormsLayout.Inspect(path);
        var candidates=forms.Where(f=>f.ControlBoxes.Contains(0)).Select(f=>f.Name).ToHashSet();
        var calls=new List<object>();
        using var input=File.OpenRead(path);
        using var pe=new PEReader(input);
        var meta=pe.GetMetadataReader();
        var fields=new HashSet<string>();
        foreach (var t in meta.TypeDefinitions)
        {
            var def=meta.GetTypeDefinition(t);
            foreach (var fid in def.GetFields())
            {
                var f=meta.GetFieldDefinition(fid);
                var sig=meta.GetBlobReader(f.Signature);
                if (sig.ReadSignatureHeader().Kind!=SignatureKind.Field || sig.RemainingBytes<2 ||
                    sig.ReadByte()!=0x12) continue;
                if (candidates.Contains(FormsLayout.TypeName(meta,sig.ReadTypeHandle())))
                    fields.Add(meta.GetString(f.Name));
            }
        }
        foreach (var t in meta.TypeDefinitions)
        {
            var def=meta.GetTypeDefinition(t);
            string owner=meta.GetString(def.Name);
            foreach (var h in def.GetMethods())
            {
                var method=meta.GetMethodDefinition(h);
                if (method.RelativeVirtualAddress==0) continue;
                var body=pe.GetMethodBody(method.RelativeVirtualAddress);
                if (body.Size>2*1024*1024) throw new InvalidDataException("Oversized method");
                var il=FormsLayout.Instructions(body.GetILReader());
                for (int i=0;i<il.Count;++i)
                {
                    var (type,name)=Member(meta,il[i]);
                    if (name.Length==0) continue;
                    string field=i>0?Field(meta,il[i-1]):"";
                    if (candidates.Contains(type) && il[i].Op==OpCodes.Newobj)
                        calls.Add(new {owner,method=meta.GetString(method.Name),type,name,
                            field=i+1<il.Count?Field(meta,il[i+1]):""});
                    if (type.StartsWith("System.Windows.Forms.",StringComparison.Ordinal) &&
                        name is "Show" or "ShowDialog" or "Hide" or "Close" or "set_Visible" or "set_Owner")
                    {
                        if (!fields.Contains(field) && i>=2) field=Field(meta,il[i-2]);
                        if (fields.Contains(field) || candidates.Contains(owner))
                            calls.Add(new {owner,method=meta.GetString(method.Name),type,name,field});
                    }
                    if (candidates.Contains(owner) && i>=2 && il[i-2].Op==OpCodes.Ldarg_0 &&
                        name=="set_Text" && il[i-1].Op==OpCodes.Ldstr)
                        calls.Add(new {owner,method=meta.GetString(method.Name),type,name,
                            length=meta.GetUserString(MetadataTokens.UserStringHandle(il[i-1].Value&0xffffff)).Length});
                }
            }
        }
        return new {formCount=forms.Count, withoutSystemControls=forms.Where(f=>candidates.Contains(f.Name)),calls};
    }
}
