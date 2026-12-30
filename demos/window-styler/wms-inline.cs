// Offline, local WMS compiler. No player, renderer or skin script is run.
// The native BUTTONGROUP owns hit testing, keyboard commands and redraws.
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Collections.Generic;
using System.Linq;
using System.IO;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Xml;
using System.Xml.Linq;

static class InlineSkin {
    static readonly Dictionary<string,byte[]> files = new Dictionary<string,byte[]>(StringComparer.OrdinalIgnoreCase);
    static readonly Color empty = Color.Magenta;
    static readonly Color[] keys = {Color.Red, Color.Lime, Color.Blue};
    static readonly HashSet<string> cleaned = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
    static bool Is(XElement el, string kind) { return el != null && el.Name.LocalName.Equals(kind,StringComparison.OrdinalIgnoreCase); }
    static XAttribute Field(XElement e,string k) { return e.Attributes().SingleOrDefault(a=>String.Equals(a.Name.LocalName,k,StringComparison.OrdinalIgnoreCase)); }
    static string Get(XElement e,string k) { return (string)Field(e,k)??""; }
    static void Set(XElement e,string k,string v) {
        var a=Field(e,k);
        if (a!=null) a.Value=v; else e.SetAttributeValue(k,v);
    }
    static void Need(bool ok,string why) { if (!ok) throw new InvalidDataException(why); }
    static int RGB(Color c) { return c.ToArgb() & 0xffffff; }
    static int Key(XElement button) {
        string code=Get(button,"mappingColor");
        Need(Regex.IsMatch(code,"^#[0-9a-fA-F]{6}$"),"Expected explicit command colors");
        return Convert.ToInt32(code.Substring(1),16);
    }
    static Bitmap Read(string name) {
        using(var stream=new MemoryStream(files[name]))
        using(var image=new Bitmap(stream)) {
            Need(image.Width<=4096 && image.Height<=4096,"Oversized skin");
            return image.Clone(new Rectangle(Point.Empty,image.Size),PixelFormat.Format24bppRgb);
        }
    }
    static void Save(string name,Bitmap bmp,bool replace=false) {
        using(var stream=new MemoryStream()) {
            bmp.Save(stream,ImageFormat.Bmp);
            if (replace) files[name]=stream.ToArray();
            else files.Add(name,stream.ToArray());
        }
    }
    // The color map is the skin's native command mask. Only the retired
    // command colors are ever erased. Keep all other art and hotspots.
    static void Retire(XElement view,XElement group,XElement[] commands) {
        string map=Get(group,"mappingImage"), background=Get(view,"backgroundImage");
        Need(background!="" && cleaned.Add(map) && cleaned.Add(background),"Ambiguous shared art");
        var colors=new HashSet<int>(commands.Select(Key));
        Need(colors.Count==commands.Length && !colors.Contains(RGB(empty)),"Ambiguous command mask");
        Need(!group.Elements().Except(commands).Any(e=>colors.Contains(Key(e))),"Shared command color");
        var states=new[]{"image","downImage","hoverImage","hoverDownImage","hoverHoverImage","disabledImage"}
            .Select(k=>Get(group,k)).Where(n=>n!="").AppendLocal(background).Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
        using(var mask=Read(map))
        using(var normal=Read(background)) {
            Need(normal.Size==mask.Size,"Mismatched view layers");
            var found=new HashSet<int>();
            for(int line=0; line<mask.Height; ++line) {
                Color? tone=null;
                for(int col=0; col<mask.Width; ++col) {
                    int c=RGB(mask.GetPixel(col,line));
                    if(c==RGB(empty) && RGB(normal.GetPixel(col,line))!=RGB(empty)) tone=normal.GetPixel(col,line);
                    if(!colors.Contains(c)) continue;
                    found.Add(c);
                    Need(tone.HasValue,"No neutral scanline sample");
                    normal.SetPixel(col,line,tone.Value);
                }
            }
            Need(found.SetEquals(colors),"Missing window action in artwork");
            foreach(var file in states) {
                if(file.Equals(background,StringComparison.OrdinalIgnoreCase)) continue;
                Need(cleaned.Add(file),"Shared state image");
                using(var state=Read(file)) {
                    Need(state.Size==mask.Size,"Mismatched state layer");
                    for(int y=0;y<mask.Height;++y) for(int x=0;x<mask.Width;++x)
                        if(colors.Contains(RGB(mask.GetPixel(x,y)))) state.SetPixel(x,y,normal.GetPixel(x,y));
                    Save(file,state,true);
                }
            }
            for(int y=0;y<mask.Height;++y) for(int x=0;x<mask.Width;++x)
                if(colors.Contains(RGB(mask.GetPixel(x,y)))) mask.SetPixel(x,y,empty);
            Save(map,mask,true);
            Save(background,normal,true);
        }
    }
    static IEnumerable<string> AppendLocal(this IEnumerable<string> names,string name) {
        foreach(var n in names) yield return n;
        yield return name;
    }
    // Intrinsic theme tiles. No application HWND, client bounds or title
    // coordinates. The existing top strip is 14 units high in this family.
    const int slot=20, height=14;
    static void Tiles(string prefix,int count,string icon) {
        foreach(string variant in new[]{"map","normal","hover","pressed","disabled","gray","grayHover","grayPressed"}) {
            using(var strip=new Bitmap(slot*count,height,PixelFormat.Format24bppRgb))
            using(var g=Graphics.FromImage(strip)) {
                g.Clear(empty);
                for(int i=0;i<count;++i) {
                    if(variant=="map") {
                        using(var fill=new SolidBrush(keys[i])) g.FillRectangle(fill,0,0,slot,height);
                    } else if(icon!="" && i==count-1) {
                        using(var badge=Read(icon)) {
                            Need(badge.Width<=slot && badge.Height<=height,"Oversized business icon");
                            g.DrawImageUnscaled(badge,4,2);
                        }
                    } else {
                        Color lamp=i==0?Color.FromArgb(255,95,87):Color.FromArgb(255,189,46);
                        if(variant=="disabled") lamp=Color.FromArgb(150,150,150);
                        if(variant.StartsWith("gray",StringComparison.Ordinal)) lamp=Color.FromArgb(181,181,181);
                        if(variant=="pressed" || variant=="grayPressed")
                            lamp=Color.FromArgb(lamp.R*4/5,lamp.G*4/5,lamp.B*4/5);
                        using(var fill=new SolidBrush(lamp)) g.FillEllipse(fill,4,1,12,12);
                        if(variant=="hover" || variant=="pressed" || variant=="grayHover" || variant=="grayPressed") {
                            using(var pen=new Pen(Color.FromArgb(76,63,49),1.4f)) {
                                if(i==0) {
                                    g.DrawLine(pen,7,4,12,9);
                                    g.DrawLine(pen,7,9,12,4);
                                } else g.DrawLine(pen,6,7,13,7);
                            }
                        }
                    }
                    g.TranslateTransform(slot,0);
                }
                Save(prefix+variant+".bmp",strip);
            }
        }
    }
    static void Rewrite(XElement view,int index) {
        string id=Get(view,"id");
        Need(Regex.IsMatch(id,@"^[\w$]+$") && Get(view,"titleBar").ToLowerInvariant()=="false","Expected custom view");
        var actions=new Dictionary<string,XElement>();
        foreach(var element in view.Descendants()) {
            var action=Get(element,"onClick");
            if(!Regex.IsMatch(action,@"\bview\s*\.\s*(?:minimize|maximize|restore|close)\s*\(",RegexOptions.IgnoreCase)) continue;
            Need(Is(element,"buttonelement") && Is(element.Parent,"buttongroup"),"Unsupported action");
            string trimmed=Regex.Replace(action,@"\s+","").TrimEnd(';');
            string save="theme.savePreference('"+id+"','false');view.close()";
            if(trimmed=="view.close()" || trimmed.Replace('"','\'')==save) actions.Add("close",element);
            else if(trimmed=="view.minimize()") actions.Add("minimize",element);
            else throw new InvalidDataException("Unknown command");
        }
        var close=actions["close"];
        var group=close.Parent;
        var ordered=actions.ContainsKey("minimize")?new[]{close,actions["minimize"]}:new[]{close};
        Need(ordered.All(e=>e.Parent==group && Get(e,"id")=="" && !e.HasElements),"Referenced command");
        var container=view;
        if(group.Parent==view) {
            Need(group.Elements().Count()>ordered.Length,"Expected shared map");
            Retire(view,group,ordered);
        } else {
            var original=group.Parent;
            Need(ordered.Length==1 && Is(original,"subview") && original.Parent==view &&
                 Get(original,"horizontalAlignment")=="right" && Get(original,"verticalAlignment")=="top" &&
                 original.Elements().Count()==1 && group.Elements().Count()==1 &&
                 Get(original,"id")=="" && Get(group,"id")=="","Expected an isolated trailing action");
            container=view.Elements().Single(e=>Is(e,"subview") && Get(e,"verticalAlignment")=="top" &&
                Get(e,"horizontalAlignment")=="stretch" && e.Elements().Any(x=>Is(x,"text")));
            Need(Get(container,"height")==height.ToString(),"Unsupported strip");
            original.Remove();
        }
        var title=container.Elements().First(e=>Is(e,"text"));
        Need(Get(title,"fontSize")=="7" && Get(title,"width")=="" && !title.HasElements &&
             container.Elements().TakeWhile(e=>e!=title).All(e=>Is(e,"player")),"Expected a leading text header");
        // WMS handles centering and stretching inside the original parent.
        var inset=Field(title,"left");
        if(inset!=null) inset.Remove();
        Set(title,"width",Get(container,"width"));
        Set(title,"horizontalAlignment","stretch");
        Set(title,"justification","center");
        var badge=container.Elements().SingleOrDefault(e=>Is(e,"button") && Get(e,"image")!="");
        string icon="";
        if(badge!=null) {
            Need(ordered.Length==2 && Get(badge,"transparencyColor").ToUpperInvariant()=="#FF00FF" &&
                 badge.Attributes().All(a=>new[]{"image","top","left","onclick","transparencycolor","accname","tooltip"}
                 .Contains(a.Name.LocalName.ToLowerInvariant())) && Get(badge,"onClick")!="","Unsupported icon");
            icon=Get(badge,"image");
        }
        string prefix="wcTitle"+index+"_";
        // A stretched subview already contributes its own frame inset.
        // Let WMS position the whole group, including the native hit map.
        int outer=0;
        if(container!=view && Field(container,"left")!=null)
            Need(Int32.TryParse(Get(container,"left"),out outer) && outer>=0 && outer<=8,
                "Unsupported leading inset");
        // Switch only the appearance. The native group keeps its map,
        // enabled flags, accessibility names and original actions.
        var groupId=prefix+"lights";
        Need(!view.DescendantsAndSelf().Any(e=>Get(e,"id").Equals(groupId,StringComparison.OrdinalIgnoreCase)) &&
            Field(view,"onFocus")==null && Field(view,"onBlur")==null,"Conflicting view focus binding");
        foreach(bool active in new[]{true,false}) {
            var names=active?new[]{"normal","hover","pressed"}:new[]{"gray","grayHover","grayPressed"};
            var attrs=new[]{"image","hoverImage","downImage"};
            Set(view,active?"onFocus":"onBlur",String.Concat(attrs.Select((a,n)=>
                groupId+"."+a+"='"+prefix+names[n]+".bmp';")));
        }
        var lamps=new XElement("BUTTONGROUP",new XAttribute("id",groupId),new XAttribute("left",8-outer),new XAttribute("horizontalAlignment","left"),new XAttribute("verticalAlignment","top"),
            new XAttribute("mappingImage",prefix+"map.bmp"),new XAttribute("image",prefix+"normal.bmp"),
            new XAttribute("hoverImage",prefix+"hover.bmp"),new XAttribute("downImage",prefix+"pressed.bmp"),
            new XAttribute("disabledImage",prefix+"disabled.bmp"),new XAttribute("transparencyColor","#FF00FF"));
        int i=0;
        foreach(var action in ordered) {
            action.Remove();
            Set(action,"mappingColor","#"+RGB(keys[i++]).ToString("X6"));
            lamps.Add(action);
        }
        if(badge!=null) {
            var action=new XElement("BUTTONELEMENT",new XAttribute("mappingColor","#"+RGB(keys[i++]).ToString("X6")),
                new XAttribute("onClick",Get(badge,"onClick")));
            if(Get(badge,"accName")!="") Set(action,"accName",Get(badge,"accName"));
            if(Get(badge,"toolTip")!="") Set(action,"upToolTip",Get(badge,"toolTip"));
            lamps.Add(action);
            badge.Remove();
        }
        Tiles(prefix,i,icon);
        container.Add(lamps);
        Console.WriteLine("prepared {0}: {1} native actions, badge={2}, parent={3}",id,ordered.Length,icon!="",container.Name);
    }
    static int Main(string[] args) {
        try {
            Need(args.Length==3,"Usage: WmsInline.exe reviewed.wmz sha256 new.wmz");
            Need(Path.GetExtension(args[2]).ToLowerInvariant()==".wmz","Expected WMZ output");
            Need(new FileInfo(args[0]).Length<=64*1024*1024,"Large input");
            byte[] data=File.ReadAllBytes(args[0]);
            using(var sha=SHA256.Create()) Need(BitConverter.ToString(sha.ComputeHash(data)).Replace("-","")
                .Equals(args[1],StringComparison.OrdinalIgnoreCase),"Unexpected source");
            using(var input=new ZipArchive(new MemoryStream(data),ZipArchiveMode.Read)) {
                Need(input.Entries.Count<=2048 && input.Entries.Sum(e=>e.Length)<=128*1024*1024,"Large theme");
                foreach(var item in input.Entries) {
                    Need(Regex.IsMatch(item.FullName,@"\A[A-Za-z0-9_$-]+\.(?:bmp|wms|js)\z",RegexOptions.IgnoreCase) &&
                        !Regex.IsMatch(item.FullName,@"^(con|prn|aux|nul|com[0-9]|lpt[0-9])\.",RegexOptions.IgnoreCase),"Unsafe resource");
                    using(var bytes=new MemoryStream()) using(var source=item.Open()) { source.CopyTo(bytes); files.Add(item.FullName,bytes.ToArray()); }
                }
            }
            var name=files.Keys.Single(n=>n.EndsWith(".wms",StringComparison.OrdinalIgnoreCase));
            XDocument doc;
            using(var reader=XmlReader.Create(new MemoryStream(files[name]),new XmlReaderSettings{DtdProcessing=DtdProcessing.Prohibit,XmlResolver=null}))
                doc=XDocument.Load(reader);
            Need(Is(doc.Root,"theme") && doc.Root.HasElements,"Expected theme");
            int index=0;
            foreach(var view in doc.Root.Elements()) {
                Need(Is(view,"view"),"Expected top-level views");
                Rewrite(view,++index);
            }
            using(var markup=new MemoryStream()) {
                using(var writer=XmlWriter.Create(markup,new XmlWriterSettings{Encoding=System.Text.Encoding.Unicode,OmitXmlDeclaration=true,Indent=true}))
                    doc.Save(writer);
                files[name]=markup.ToArray();
            }
            using(var buffer=new MemoryStream()) {
                using(var result=new ZipArchive(buffer,ZipArchiveMode.Create,true))
                    foreach(var pair in files) using(var f=result.CreateEntry(pair.Key).Open()) f.Write(pair.Value,0,pair.Value.Length);
                using(var dest=new FileStream(args[2],FileMode.CreateNew,FileAccess.Write)) buffer.WriteTo(dest);
            }
            return 0;
        } catch(Exception ex) { Console.Error.WriteLine(ex.Message); return 1; }
    }
}
