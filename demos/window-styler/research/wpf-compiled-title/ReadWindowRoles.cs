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

// Read only declared window and event relationships. Never run the application's entry point.
public static class WindowRoles
{
    public static List<object> Inspect(string file, string extraType = null)
    {
        using var input = File.OpenRead(file);
        using var pe = new PEReader(input);
        var meta = pe.GetMetadataReader();
        var windows = new List<object>();
        foreach (var handle in meta.TypeDefinitions)
        {
            var type = meta.GetTypeDefinition(handle);
            var name = meta.GetString(type.Name);
            if (type.BaseType.IsNil) continue;
            var parent = FormsLayout.TypeName(meta,type.BaseType);
            if (!(name == extraType || name.EndsWith("Window") || parent.EndsWith("Window") || parent.EndsWith(".Application") ||
                  parent.EndsWith(".UserControl"))) continue;
            var members = new List<object>();
            foreach (var mh in type.GetMethods())
            {
                var method=meta.GetMethodDefinition(mh);
                var member=meta.GetString(method.Name);
                if (!Regex.IsMatch(member, @"(^\.[c]*ctor$|click|onloaded|onclosed|closing|sourceinitialized|initializecomponent|\.connect$|^oninitialized$|^oncontentrendered$|^getxcodepath$|^onstartup$|^onstatechanged$|^onactivated$|^onapplytemplate$)",RegexOptions.IgnoreCase)) continue;
                if (method.RelativeVirtualAddress == 0) continue;
                var calls = new HashSet<string>();
                var code=pe.GetMethodBody(method.RelativeVirtualAddress).GetILReader();
                foreach (var op in FormsLayout.Instructions(code))
                {
                    if (op.Op.OperandType != OperandType.InlineMethod) continue;
                    var reference = MetadataTokens.EntityHandle(op.Value);
                    if (reference.Kind==HandleKind.MethodSpecification)
                        reference=meta.GetMethodSpecification((MethodSpecificationHandle)reference).Method;
                    if (reference.Kind==HandleKind.MemberReference)
                    {
                        var r=meta.GetMemberReference((MemberReferenceHandle)reference);
                        calls.Add(FormsLayout.TypeName(meta,r.Parent)+"."+meta.GetString(r.Name));
                    }
                    else if (reference.Kind==HandleKind.MethodDefinition)
                    {
                        var m=meta.GetMethodDefinition((MethodDefinitionHandle)reference);
                        calls.Add(FormsLayout.TypeName(meta,m.GetDeclaringType())+"."+meta.GetString(m.Name));
                    }
                }
                members.Add(new {member, parameters=method.GetParameters().Count, calls});
            }
            windows.Add(new {ns=meta.GetString(type.Namespace), name, parent, members});
        }
        return windows;
    }
}
