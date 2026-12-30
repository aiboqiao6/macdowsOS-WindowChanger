// Static WPF relationships only. Do not execute the application or deserialize its resources.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

namespace WindowChanger.Inventory;

public static class WpfWindowRoles
{
    public static object Inspect(PEReader pe)
    {
        var md = pe.GetMetadataReader();
        var roles = new List<object>();
        int methodsRead = 0, unavailable = 0, noIL = 0;
        foreach (var handle in md.TypeDefinitions)
        {
            var type = md.GetTypeDefinition(handle);
            var parent = type.BaseType.IsNil ? "" : FormsLayout.TypeName(md, type.BaseType);
            var name = md.GetString(type.Name);
            bool title = parent == "System.Windows.Controls.UserControl" &&
                (name.Contains("TitleBar", StringComparison.OrdinalIgnoreCase) ||
                 name.Contains("Caption", StringComparison.OrdinalIgnoreCase));
            bool view = title || parent == "System.Windows.Window";
            var fields = new List<string>();
            if (view) foreach (var fh in type.GetFields())
            {
                var sig = md.GetBlobReader(md.GetFieldDefinition(fh).Signature);
                if (sig.ReadSignatureHeader().Kind != SignatureKind.Field ||
                    sig.ReadSignatureTypeCode() != SignatureTypeCode.TypeHandle) continue;
                var fieldType = FormsLayout.TypeName(md, sig.ReadTypeHandle());
                if (fieldType.StartsWith("System.Windows.") || fieldType.Contains("TitleBar"))
                    fields.Add(fieldType);
            }
            var calls = new List<object>();
            int inspected = 0, unreadable = 0, noBody = 0;
            foreach (var mh in type.GetMethods())
            {
                var method = md.GetMethodDefinition(mh);
                if (method.RelativeVirtualAddress == 0) { ++noBody; continue; }
                var operations = new SortedSet<string>(StringComparer.Ordinal);
                try
                {
                    var body = pe.GetMethodBody(method.RelativeVirtualAddress);
                    foreach (var ins in FormsLayout.Instructions(body.GetILReader()))
                    {
                        if (ins.Op != OpCodes.Call && ins.Op != OpCodes.Callvirt &&
                            ins.Op != OpCodes.Newobj) continue;
                        var target = MetadataTokens.EntityHandle(ins.Value);
                        if (target.Kind != HandleKind.MemberReference) continue;
                        var member = md.GetMemberReference((MemberReferenceHandle)target);
                        if (member.Parent.Kind != HandleKind.TypeReference) continue;
                        var declaring = md.GetTypeReference((TypeReferenceHandle)member.Parent);
                        if (declaring.ResolutionScope.Kind != HandleKind.AssemblyReference) continue;
                        var library = md.GetAssemblyReference((AssemblyReferenceHandle)declaring.ResolutionScope);
                        var owner = FormsLayout.TypeName(md, member.Parent);
                        var assembly = md.GetString(library.Name);
                        if (assembly != "PresentationFramework" &&
                            !(assembly == "PresentationCore" && owner == "System.Windows.Input.CommandBinding")) continue;
                        if (!view && owner != "System.Windows.SystemCommands" &&
                            owner != "System.Windows.Input.CommandBinding") continue;
                        var op = md.GetString(member.Name);
                        if (owner == "System.Windows.SystemCommands" ||
                            owner == "System.Windows.Shell.WindowChrome" ||
                            (owner == "System.Windows.Window" && op is "DragMove" or "Close" or
                                "set_WindowStyle" or "set_WindowState" or "set_ResizeMode" or "add_StateChanged") ||
                            (owner == "System.Windows.Controls.Primitives.ButtonBase" &&
                                op is "set_Command" or "add_Click" or "set_CommandTarget") ||
                            (owner == "System.Windows.Input.CommandBinding" && op == ".ctor"))
                            operations.Add(owner + "." + op);
                    }
                    ++inspected;
                }
                catch (Exception ex) when (ex is BadImageFormatException or OverflowException or ArgumentException) { ++unreadable; continue; }
                if (operations.Count > 0)
                    calls.Add(new { method = MetadataTokens.GetRowNumber(mh), operations });
            }
            methodsRead += inspected;
            unavailable += unreadable;
            noIL += noBody;
            if (view || calls.Count != 0)
                roles.Add(new { name = view || System.Text.RegularExpressions.Regex.IsMatch(name, @"^[a-zA-Z_][a-zA-Z0-9_]{0,80}$")
                                    ? name : "TypeDef#" + MetadataTokens.GetRowNumber(handle),
                                parent, fields = fields.OrderBy(n => n).ToArray(), inspected, noBody, unreadable, calls });
        }
        return new { methodsRead, unavailable, noIL, views = roles };
    }
}
