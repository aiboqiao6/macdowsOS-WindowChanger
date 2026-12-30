// Static layout ownership only. No target assembly is loaded or executed.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Text.RegularExpressions;

namespace WindowChanger.Inventory;

public static class RibbonLayout
{
    static string Method(MetadataReader meta, EntityHandle handle)
    {
        if (handle.Kind == HandleKind.MemberReference)
        {
            var refData = meta.GetMemberReference((MemberReferenceHandle)handle);
            return FormsLayout.TypeName(meta, refData.Parent) + "." + meta.GetString(refData.Name);
        }
        if (handle.Kind != HandleKind.MethodDefinition) return "";
        var method = meta.GetMethodDefinition((MethodDefinitionHandle)handle);
        return FormsLayout.TypeName(meta, method.GetDeclaringType()) + "." + meta.GetString(method.Name);
    }

    // Check the whole caller, including helper classes that create a manager
    // on behalf of a form. A reference to the library alone says little about
    // which windows actually have a Ribbon.
    public static object InspectCaller(string file)
    {
        const string tools = "Infragistics.Win.UltraWinToolbars.";
        var calls = new List<object>();
        var fields = new List<object>();
        // Resource-only dialog types may have no activation in this assembly.
        // Record direct construction separately from calls to show a form.
        var formCalls = new List<object>();
        var forms = FormsLayout.Inspect(file).Select(f => new { f.Name, f.Borders, f.ControlBoxes,
            f.UnsupportedMethods, f.IndirectSetters }).ToArray();
        var constructors = forms.Select(f => f.Name + "..ctor").ToHashSet(StringComparer.Ordinal);
        using var input = File.OpenRead(file);
        using var pe = new PEReader(input);
        var meta = pe.GetMetadataReader();
        foreach (var handle in meta.TypeDefinitions)
        {
            var type = meta.GetTypeDefinition(handle);
            string owner = meta.GetString(type.Name);
            foreach (var fh in type.GetFields())
            {
                var field = meta.GetFieldDefinition(fh);
                var sig = meta.GetBlobReader(field.Signature);
                if (sig.ReadSignatureHeader().Kind != SignatureKind.Field ||
                    sig.ReadSignatureTypeCode() != SignatureTypeCode.TypeHandle) continue;
                string name = FormsLayout.TypeName(meta, sig.ReadTypeHandle());
                if (name == tools + "UltraToolbarsManager" || name == tools + "UltraToolbarsDockArea")
                    fields.Add(new { owner, name });
            }
            foreach (var mh in type.GetMethods())
            {
                var m = meta.GetMethodDefinition(mh);
                if (m.RelativeVirtualAddress == 0) continue;
                var body = pe.GetMethodBody(m.RelativeVirtualAddress);
                if (body.Size > 2 * 1024 * 1024) throw new InvalidDataException("Oversized method");
                foreach (var ins in FormsLayout.Instructions(body.GetILReader()))
                {
                    if (ins.Op != OpCodes.Newobj && ins.Op != OpCodes.Call && ins.Op != OpCodes.Callvirt) continue;
                    string member = Method(meta, MetadataTokens.EntityHandle(ins.Value));
                    if ((ins.Op == OpCodes.Newobj && constructors.Contains(member)) ||
                        member is "System.Windows.Forms.Form.ShowDialog" or "System.Windows.Forms.Form.Show"
                            or "System.Windows.Forms.Control.Show" or "System.Windows.Forms.Application.Run")
                        formCalls.Add(new { owner, method = meta.GetString(m.Name), target = member });
                    if (!member.StartsWith(tools, StringComparison.Ordinal)) continue;
                    string target = member.Substring(tools.Length);
                    if (target is "UltraToolbarsManager..ctor" or "UltraToolbarsManager.set_FormDisplayStyle"
                        or "UltraToolbarsManager.set_DockWithinContainer" or "UltraToolbarsManager.get_Toolbars"
                        or "UltraToolbar..ctor" or "Ribbon.set_Visible" or "Ribbon.set_FileMenuStyle")
                        calls.Add(new { owner, method = meta.GetString(m.Name), target });
                }
            }
        }
        return new { forms, fields, calls, formCalls };
    }

    public static List<object> Inspect(string file)
    {
        using var input = File.OpenRead(file);
        using var pe = new PEReader(input);
        var meta = pe.GetMetadataReader();
        var report = new List<object>();
        foreach (var handle in meta.TypeDefinitions)
        {
            var type = meta.GetTypeDefinition(handle);
            var name = meta.GetString(type.Name);
            if (!Regex.IsMatch(name, @"^(RibbonCaption(Area|Button)UIElement|Qat(Top|Bottom)AreaUIElement|QuickAccessToolbar(Settings|SettingsResolved)?|Ribbon|RibbonUIElement|RibbonAreaUIElement|UltraToolbarsManager|UltraToolbarBase|ToolsCollectionBase|ToolsCollection|ToolbarToolsCollection|RibbonMetrics|ToolbarUIElement|UltraToolbar|ToolbarToolsCollectionBase|ToolbarSettingsBase|ApplicationMenuButtonUIElement|RibbonTabAreaUIElement)$")) continue;
            var api = new List<string>();
            var positions = new Dictionary<string, List<string>>();
            foreach (var mh in type.GetMethods())
            {
                var method = meta.GetMethodDefinition(mh);
                var member = meta.GetString(method.Name);
                if ((method.Attributes & MethodAttributes.MemberAccessMask) == MethodAttributes.Public &&
                    Regex.IsMatch(member, "Caption|Buttons|QuickAccess|Qat|Location|Placement|Insert|Tools|Visible|DisplayStyle|ApplicationMenu|FormDisplayStyle|SystemMenu|Alignment|RightToLeft|Customize|Order|CreationFilter"))
                    api.Add(member);
                if (method.RelativeVirtualAddress == 0 || !Regex.IsMatch(member,
                    @"^(PositionChildElements|PositionCaptionButton|PositionQat.*|IsSystemMenuVisibleInCaption|get_CaptionSystemMenu|get_IsQatAboveRibbon|get_QatExtentOnTop|get_Tools|GetCaptionAreaButtons|OnFormCaptionButtonClicked|IsFormCaptionButtonEnabled|get_IsCaptionAreaVisible|get_QatAreaElement|ButtonClick|PositionApplicationMenu.*|PositionRibbonCaption.*)$")) continue;
                var body = pe.GetMethodBody(method.RelativeVirtualAddress);
                if (body.Size > 1024 * 1024) throw new BadImageFormatException();
                var calls = new List<string>();
                foreach (var ins in FormsLayout.Instructions(body.GetILReader()))
                {
                    if (ins.Op != OpCodes.Call && ins.Op != OpCodes.Callvirt && ins.Op != OpCodes.Newobj) continue;
                    var target = Method(meta, MetadataTokens.EntityHandle(ins.Value));
                    if (target.Length > 0 && !calls.Contains(target)) calls.Add(target);
                }
                positions[member + "#" + positions.Count] = calls;
            }
            report.Add(new { name, parent = FormsLayout.TypeName(meta, type.BaseType), api = api.Distinct().ToArray(), positions });
        }
        return report;
    }
}
