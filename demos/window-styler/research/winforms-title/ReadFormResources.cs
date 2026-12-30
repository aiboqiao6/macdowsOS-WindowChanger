// Read only layout metadata from local managed images. Never load the
// application, invoke the designer, or deserialize a resource object.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Resources;

namespace WindowChanger.Inventory;

public static class FormResources
{
    static string Member(MetadataReader meta, FormsLayout.Instruction ins)
    {
        if (ins.Op != OpCodes.Call && ins.Op != OpCodes.Callvirt && ins.Op != OpCodes.Newobj) return "";
        var h = MetadataTokens.EntityHandle(ins.Value);
        if (h.Kind != HandleKind.MemberReference) return "";
        var m = meta.GetMemberReference((MemberReferenceHandle)h);
        return FormsLayout.TypeName(meta, m.Parent) + "." + meta.GetString(m.Name);
    }

    static string Source(MetadataReader meta, FormsLayout.Instruction ins)
    {
        if (ins.Op == OpCodes.Ldfld)
        {
            var f = MetadataTokens.EntityHandle(ins.Value);
            if (f.Kind == HandleKind.FieldDefinition)
                return "field " + meta.GetString(meta.GetFieldDefinition((FieldDefinitionHandle)f).Name);
        }
        var member = Member(meta, ins);
        if (member.Length != 0) return member;
        return ins.Op.Name + (ins.Op == OpCodes.Ldc_I4 || ins.Op == OpCodes.Ldc_I4_S ? " " + ins.Value : "");
    }

    static object ReadSet(PEReader image, ManifestResource entry, string name, bool form,
        Func<string,byte[],int?> readEnum)
    {
        if (!entry.Implementation.IsNil) return new { name, form, status = "linked" };
        var block = image.GetSectionData(image.PEHeaders.CorHeader.ResourcesDirectory.RelativeVirtualAddress);
        int start = checked((int)entry.Offset);
        var reader = block.GetReader(start, block.Length - start);
        int size = reader.ReadInt32();
        if (size < 12 || size > reader.RemainingBytes || size > 32 * 1024 * 1024)
            return new { name, form, status = "size" };
        using var bytes = new MemoryStream(reader.ReadBytes(size), false);
        byte[] unpacked = null;
        // ResourceManager headers can name a vendor-specific reader. Never
        // instantiate it or treat a skipped set as a set with no layout keys.
        using (var header = new BinaryReader(bytes, System.Text.Encoding.UTF8, true))
        {
            if (header.ReadInt32() == ResourceManager.MagicNumber && header.ReadInt32() == 1)
            {
                int length = header.ReadInt32();
                if (length <= 0 || length > size - bytes.Position)
                    return new { name, form, status = "header" };
                string readerType = header.ReadString().Split(',')[0];
                if (readerType == "Microsoft.TeamFoundation.Client.GzipResourceReader")
                {
                    // This envelope stores a byte count and a raw Deflate stream
                    // containing a complete, ordinary .resources image.
                    bytes.Position = 12L + length;
                    int expanded = header.ReadInt32();
                    if (expanded < 12 || expanded > 32 * 1024 * 1024)
                        return new { name, form, status = "expanded-size" };
                    using var inflate = new DeflateStream(bytes, CompressionMode.Decompress, true);
                    unpacked = new byte[expanded];
                    inflate.ReadExactly(unpacked);
                    if (inflate.ReadByte() != -1 || BitConverter.ToInt32(unpacked) != ResourceManager.MagicNumber)
                        return new { name, form, status = "invalid-payload" };
                }
                else if (readerType != typeof(ResourceReader).FullName)
                    return new { name, form, status = "custom-reader", readerType };
            }
        }
        bytes.Position = 0;
        using var data = new ResourceReader(unpacked == null ? bytes : new MemoryStream(unpacked, false));
        var keys = data.GetEnumerator();
        int count = 0;
        var hints = new List<object>();
        var parents = new Dictionary<string,string>();
        var controls = new Dictionary<string,string>();
        while (keys.MoveNext())
        {
            if (++count > 100000) throw new InvalidDataException("Too many resource names");
            var key = (string)keys.Key;
            int dot = key.LastIndexOf('.');
            if (dot <= 0) continue;
            string prop = key.Substring(dot+1);
            bool design = key.StartsWith(">>",StringComparison.Ordinal) && prop is "Parent" or "Type";
            if (!design && prop is not ("FormBorderStyle" or "ControlBox" or "MaximizeBox" or
                "MinimizeBox" or "IsMdiContainer" or "Dock" or "GripStyle" or "MainMenuStrip")) continue;
            data.GetResourceData(key, out string type, out byte[] raw);
            if (design)
            {
                if (type != "ResourceTypeCode.String" || raw.Length > 8192 || dot <= 2) continue;
                using var text = new BinaryReader(new MemoryStream(raw, false));
                string value = text.ReadString();
                var id = key.Substring(2, dot-2);
                if (prop == "Parent") parents[id] = value;
                else controls[id] = value.Split(',')[0];
                continue;
            }
            // Read only the numeric value of known enum records. Never use
            // ResourceReader.Value, GetObject or the application's type loader.
            int? primitive = type switch {
                "ResourceTypeCode.Boolean" when raw.Length == 1 => raw[0],
                "ResourceTypeCode.Int32" when raw.Length == 4 => BitConverter.ToInt32(raw),
                _ when raw.Length < 2048 && type.Split(',')[0] is "System.Windows.Forms.DockStyle" or
                    "System.Windows.Forms.FormBorderStyle" => readEnum(type.Split(',')[0], raw),
                _ => null
            };
            hints.Add(new { key, type = type.Split(',')[0], primitive });
        }
        var strips = controls.Where(kv=>kv.Value.EndsWith("ToolStrip",StringComparison.Ordinal) ||
            kv.Value.EndsWith("MenuStrip",StringComparison.Ordinal)).Select(kv=>new {
                id=kv.Key, type=kv.Value, parent=parents.GetValueOrDefault(kv.Key)
            }).ToArray();
        var layout = controls.Where(kv=>kv.Value.StartsWith("System.Windows.Forms.",StringComparison.Ordinal))
            .Select(kv=>new { id=kv.Key, type=kv.Value, parent=parents.GetValueOrDefault(kv.Key) }).ToArray();
        return new { name, form, status = "read", compressed = unpacked != null, count, hints, strips, layout, types=controls.Count, owners=parents.Count };
    }

    public static object Inspect(string path, Func<string,byte[],int?> readEnum)
    {
        using var input = File.OpenRead(path);
        using var pe = new PEReader(input);
        var meta = pe.GetMetadataReader();
        var forms = new HashSet<string>();
        var calls = new List<object>();
        foreach (var h in meta.TypeDefinitions)
        {
            var t = meta.GetTypeDefinition(h);
            var parent = t.BaseType;
            for (int n=0; n<64 && !parent.IsNil && parent.Kind==HandleKind.TypeDefinition; ++n)
                parent = meta.GetTypeDefinition((TypeDefinitionHandle)parent).BaseType;
            if (parent.IsNil || FormsLayout.TypeName(meta,parent)!="System.Windows.Forms.Form") continue;
            string ns=meta.GetString(t.Namespace), name=meta.GetString(t.Name);
            string form = ns.Length==0 ? name : ns+"."+name;
            forms.Add(form);
            foreach (var mh in t.GetMethods())
            {
                var m=meta.GetMethodDefinition(mh);
                if (m.RelativeVirtualAddress==0) continue;
                string method=meta.GetString(m.Name);
                var body=pe.GetMethodBody(m.RelativeVirtualAddress);
                if (body.Size > 2*1024*1024) throw new InvalidDataException("Unexpected method size");
                var il=FormsLayout.Instructions(body.GetILReader());
                for (int i=0;i<il.Count;++i)
                {
                    var target=Member(meta,il[i]);
                    if (target=="System.ComponentModel.ComponentResourceManager.ApplyResources")
                    {
                        string resource = i>0 && il[i-1].Op==OpCodes.Ldstr ?
                            meta.GetUserString(MetadataTokens.UserStringHandle(il[i-1].Value & 0x00ffffff)) : null;
                        calls.Add(new { form, method, operation="ApplyResources", resource });
                    }
                    if (i<2 || !target.StartsWith("System.Windows.Forms.",StringComparison.Ordinal)) continue;
                    var operation=target.Substring(target.LastIndexOf('.')+1);
                    if (operation is "set_AcceptButton" or "set_CancelButton" or "set_DialogResult") {
                        calls.Add(new { form, method, operation, subject=Source(meta,il[i-1]),
                            field=operation=="set_DialogResult" ? Source(meta,il[i-2]) : null });
                    }
                    if (operation is "set_FormBorderStyle" or "set_ControlBox" or "set_Dock" or
                        "set_MainMenuStrip" or "set_IsMdiContainer")
                        calls.Add(new { form, method, operation, receiver=Source(meta,il[i-2]), value=Source(meta,il[i-1]) });
                }
            }
        }
        var sets = new List<object>();
        foreach (var handle in meta.ManifestResources)
        {
            var resource=meta.GetManifestResource(handle);
            string name=meta.GetString(resource.Name);
            if (!name.EndsWith(".resources",StringComparison.Ordinal)) continue;
            name=name.Substring(0,name.Length-10);
            sets.Add(ReadSet(pe,resource,name,forms.Contains(name),readEnum));
        }
        return new { forms, calls, sets };
    }
}
