// Only decode static designer operations on Form subclasses. Never load the target assembly.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

namespace WindowChanger.Inventory;

public sealed class FormsLayout
{
    public string Name { get; set; }
    public string ExternalBase { get; set; }
    public List<int> Borders { get; } = new();
    public List<int> MinimizeBoxes { get; } = new();
    public List<int> MaximizeBoxes { get; } = new();
    public Dictionary<string,string> LocalControlTypes { get; } = new();
    public List<int> ControlBoxes { get; } = new();
    public Dictionary<string, string> Fields { get; } = new();
    public Dictionary<string, int> Dock { get; } = new();
    public Dictionary<string, string> Owner { get; } = new();
    public Dictionary<string, List<string>> Events { get; } = new();
    public int UnsupportedMethods { get; private set; }
    public int IndirectSetters { get; private set; }
    internal readonly record struct Instruction(OpCode Op, int Value);
    static readonly Dictionary<short, OpCode> codes = typeof(OpCodes).GetFields()
        .Where(f => f.FieldType == typeof(OpCode)).Select(f => (OpCode)f.GetValue(null)).ToDictionary(op => op.Value);

    internal static List<Instruction> Instructions(BlobReader b)
    {
        var result = new List<Instruction>();
        while (b.RemainingBytes > 0)
        {
            short raw = b.ReadByte();
            if (raw == 254) raw = unchecked((short)(0xfe00 | b.ReadByte()));
            if (!codes.TryGetValue(raw, out var op)) throw new BadImageFormatException();
            int size = op.OperandType switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
                OperandType.InlineVar => 2,
                OperandType.InlineI8 or OperandType.InlineR => 8,
                OperandType.InlineSwitch => checked(b.ReadInt32() * 4),
                _ => 4
            };
            if (size < 0 || size > b.RemainingBytes) throw new BadImageFormatException();
            int arg = 0;
            if (size == 4) arg = b.ReadInt32();
            else if (size == 1) arg = b.ReadSByte();
            else b.Offset += size;
            if (op != OpCodes.Nop) result.Add(new(op, arg));
        }
        return result;
    }

    internal static string TypeName(MetadataReader meta, EntityHandle h)
    {
        if (h.Kind == HandleKind.TypeDefinition)
            return meta.GetString(meta.GetTypeDefinition((TypeDefinitionHandle)h).Name);
        if (h.Kind != HandleKind.TypeReference) return "";
        var t = meta.GetTypeReference((TypeReferenceHandle)h);
        if (t.ResolutionScope.Kind == HandleKind.TypeReference && meta.GetString(t.Name) == "ControlCollection")
        {
            var outer = meta.GetTypeReference((TypeReferenceHandle)t.ResolutionScope);
            return meta.GetString(outer.Namespace) + "." + meta.GetString(outer.Name) + ".ControlCollection";
        }
        return meta.GetString(t.Namespace) + "." + meta.GetString(t.Name);
    }

    static string Call(MetadataReader meta, Instruction ins)
    {
        if (ins.Op != OpCodes.Call && ins.Op != OpCodes.Callvirt) return "";
        var h = MetadataTokens.EntityHandle(ins.Value);
        if (h.Kind != HandleKind.MemberReference) return "";
        var m = meta.GetMemberReference((MemberReferenceHandle)h);
        if (!TypeName(meta, m.Parent).StartsWith("System.Windows.Forms.", StringComparison.Ordinal)) return "";
        return meta.GetString(m.Name);
    }

    string Target(MetadataReader meta, List<Instruction> il, int i)
    {
        if (i < 0) return null;
        if (il[i].Op == OpCodes.Ldarg_0) return "$form";
        if (i == 0 || il[i].Op != OpCodes.Ldfld || il[i-1].Op != OpCodes.Ldarg_0) return null;
        var h = MetadataTokens.EntityHandle(il[i].Value);
        if (h.Kind != HandleKind.FieldDefinition) return null;
        var field = meta.GetFieldDefinition((FieldDefinitionHandle)h);
        var key = meta.GetString(field.Name);
        var sig = meta.GetBlobReader(field.Signature);
        if (sig.ReadSignatureHeader().Kind == SignatureKind.Field &&
            sig.ReadSignatureTypeCode() == SignatureTypeCode.TypeHandle)
        {
            var type = sig.ReadTypeHandle();
            Fields[key] = TypeName(meta, type);
            if (type.Kind == HandleKind.TypeDefinition)
            {
                var parent = type;
                for (int depth = 0; depth < 64 && !parent.IsNil && parent.Kind == HandleKind.TypeDefinition; ++depth)
                    parent = meta.GetTypeDefinition((TypeDefinitionHandle)parent).BaseType;
                if (!parent.IsNil) LocalControlTypes[Fields[key]] = TypeName(meta, parent);
            }
        }
        return key;
    }

    void Scan(MetadataReader meta, List<Instruction> il)
    {
        for (int i = 2; i < il.Count; ++i)
        {
            var name = Call(meta, il[i]);
            if (name is "set_FormBorderStyle" or "set_ControlBox" or "set_MinimizeBox" or "set_MaximizeBox" or "set_Dock")
            {
                var receiver = Target(meta, il, i-2);
                var literal = il[i-1];
                int? value = literal.Op.Value >= OpCodes.Ldc_I4_0.Value && literal.Op.Value <= OpCodes.Ldc_I4_8.Value
                    ? literal.Op.Value - OpCodes.Ldc_I4_0.Value
                    : literal.Op == OpCodes.Ldc_I4 || literal.Op == OpCodes.Ldc_I4_S ? literal.Value : null;
                if (receiver == null || !value.HasValue) { ++IndirectSetters; continue; }
                if (name == "set_Dock") Dock[receiver] = value.Value;
                else if (receiver == "$form") (name switch {
                    "set_MinimizeBox" => MinimizeBoxes, "set_MaximizeBox" => MaximizeBoxes,
                    "set_ControlBox" => ControlBoxes, _ => Borders
                }).Add(value.Value);
            }
            else if (name == "Add" && i >= 6 && Call(meta, il[i-5]) == "get_Controls" &&
                     TypeName(meta, meta.GetMemberReference((MemberReferenceHandle)MetadataTokens.EntityHandle(il[i].Value)).Parent)
                         == "System.Windows.Forms.TableLayoutControlCollection")
            {
                // Controls.Add(control, column, row). Neither index determines title placement.
                var parent = Target(meta, il, i-6);
                var child = Target(meta, il, i-3);
                if (parent != null && child != null && child != "$form") Owner[child] = parent;
            }
            else if (name == "Add" && i >= 4 && Call(meta, il[i-3]) == "get_Controls")
            {
                var parent = Target(meta, il, i-4);
                var child = Target(meta, il, i-1);
                if (parent != null && child != null && child != "$form") Owner[child] = parent;
            }
            else if (name is "add_Click" or "add_MouseDown" or "add_MouseMove" or "add_DoubleClick" or "add_MouseUp")
            {
                if (i < 4 || il[i-1].Op != OpCodes.Newobj || il[i-2].Op != OpCodes.Ldftn ||
                    il[i-3].Op != OpCodes.Ldarg_0) continue;
                var field = Target(meta, il, i-4);
                if (field == null) continue;
                if (!Events.TryGetValue(field, out var events)) Events[field] = events = new();
                events.Add(name.Substring(4));
            }
        }
    }

    public static List<FormsLayout> Inspect(string path)
    {
        using var stream = File.OpenRead(path);
        using var pe = new PEReader(stream);
        return Inspect(pe);
    }

    public static List<FormsLayout> Inspect(PEReader pe)
    {
        var meta = pe.GetMetadataReader();
        var forms = new List<FormsLayout>();
        foreach (var h in meta.TypeDefinitions)
        {
            var t = meta.GetTypeDefinition(h);
            var parent = t.BaseType;
            for (int n = 0; n < 64 && !parent.IsNil && parent.Kind == HandleKind.TypeDefinition; ++n)
                parent = meta.GetTypeDefinition((TypeDefinitionHandle)parent).BaseType;
            if (parent.IsNil) continue;
            // A designer can inherit its caption from a separate UI assembly.
            // Keep that distinction without loading any application dependencies.
            var baseName = TypeName(meta, parent);
            if (baseName is not ("System.Windows.Forms.Form" or "AntdUI.Window" or
                "MaterialSkin.Controls.MaterialForm" or "MaterialSkin.Controls.FlexibleMaterialForm")) continue;
            var result = new FormsLayout { Name = meta.GetString(t.Name), ExternalBase = baseName };
            foreach (var method in t.GetMethods())
            {
                var m = meta.GetMethodDefinition(method);
                if (m.RelativeVirtualAddress == 0 || m.Attributes.HasFlag(MethodAttributes.Static)) continue;
                try
                {
                    var body = pe.GetMethodBody(m.RelativeVirtualAddress);
                    if (body.Size > 2 * 1024 * 1024) { ++result.UnsupportedMethods; continue; }
                    result.Scan(meta, Instructions(body.GetILReader()));
                }
                catch (Exception error) when (error is BadImageFormatException or ArgumentException or OverflowException)
                { ++result.UnsupportedMethods; }
            }
            forms.Add(result);
        }
        return forms;
    }
}
