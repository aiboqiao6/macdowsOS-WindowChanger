// Per-launch activation for co-located, release-build x64 Qt Widgets kits.
// No desktop hooks, registry edits, global environment or host executable list.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;
using System.Web.Script.Serialization;

internal static class QtHostStart {
    public class Payload { public string path {get;set;} public string sha256 {get;set;} }
    public class Manifest { public List<Payload> files {get;set;} }
    static void Check(bool ok, string why) { if(!ok) throw new InvalidDataException(why); }
    static void X64(string file) {
        using (var f = new BinaryReader(File.OpenRead(file))) {
            Check(f.ReadUInt16()==0x5a4d,"Missing DOS header");
            f.BaseStream.Position=60;
            f.BaseStream.Position=f.ReadUInt32();
            Check(f.ReadUInt32()==0x4550 && f.ReadUInt16()==0x8664,"An x64 build is required: "+file);
        }
    }
    // Resolve file-backed PE imports without loading host code.
    static HashSet<string> Imports(string file) {
        X64(file);
        var names=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        using(var f=new BinaryReader(File.OpenRead(file))) {
            var stream=f.BaseStream;
            stream.Position=60;
            long pe=f.ReadUInt32();
            stream.Position=pe+6;
            int count=f.ReadUInt16();
            stream.Position=pe+20;
            int size=f.ReadUInt16();
            long optional=pe+24;
            stream.Position=optional;
            Check(f.ReadUInt16()==0x20b && size>=128 && count>0 && count<=96,"Invalid PE32+");
            stream.Position=optional+108;
            Check(f.ReadUInt32()>=2,"No import directory");
            stream.Position=optional+120;
            uint start=f.ReadUInt32(), length=f.ReadUInt32();
            Func<long,long> offset=delegate(long rva) {
                for(int i=0;i<count;i++) {
                    stream.Position=optional+size+i*40+12;
                    long delta=rva-f.ReadUInt32();
                    long bytes=f.ReadUInt32(),raw=f.ReadUInt32();
                    if(delta>=0 && delta<bytes && raw+delta<stream.Length) return raw+delta;
                }
                throw new InvalidDataException("Invalid import RVA");
            };
            for(long i=0;i+20<=length && i<4096*20;i+=20) {
                stream.Position=offset(start+i+12);
                uint name=f.ReadUInt32();
                if(name==0) return names;
                stream.Position=offset(name);
                var buffer=new StringBuilder();
                for(int b;(b=f.ReadByte())!=0;) {
                    Check(buffer.Length<512,"Invalid import name");
                    buffer.Append((char)b);
                }
                names.Add(buffer.ToString());
            }
            throw new InvalidDataException("Invalid import table");
        }
    }
    static string VersionOf(string file) {
        X64(file);
        var v=FileVersionInfo.GetVersionInfo(file);
        return v.FileMajorPart+"."+v.FileMinorPart+"."+v.FileBuildPart;
    }
    static string Plugin(string host, string dir, out bool titleOnly, out string frameSpec) {
        X64(host);
        var bin=Path.GetDirectoryName(host);
        bool six=File.Exists(Path.Combine(bin,"Qt6Widgets.dll"));
        Check(six!=File.Exists(Path.Combine(bin,"Qt5Widgets.dll")),"Expected one local Widgets runtime");
        string prefix=six?"Qt6":"Qt5";
        var core=Path.Combine(bin,prefix+"Core.dll");
        string version=VersionOf(core);
        Check(version.StartsWith(six?"6.":"5."),"Incompatible Qt major version");
        foreach(var lib in new[]{"Gui","Widgets"})
            Check(version==VersionOf(Path.Combine(bin,prefix+lib+".dll")),"Qt module versions differ");
        var target=Imports(host);
        Check(target.Contains(prefix+"Widgets.dll") && target.Contains(prefix+"Core.dll"),
            "Expected direct release Widgets and Core imports");
        var imports=Imports(core);
        bool mingw=imports.Contains("libstdc++-6.dll");
        bool msvc=imports.Contains("msvcp140.dll");
        Check(mingw!=msvc,"Ambiguous compiler ABI");
        titleOnly=version=="5.15.19" && msvc;
        // The 6.4.1 MSVC generic plugin has no dependency on private
        // Widgets layout types. Only allow the separately verified runtime.
        string sdk=titleOnly?"5.15.2":msvc && version=="6.8.7"?"6.4.1":version;
        string kit="qt-"+sdk+(mingw?"-mingw":"");
        string key="host/"+kit+"/generic/WindowChangerMdi.dll";
        var file=Path.Combine(dir,key);
        X64(file);
        string manifest=File.ReadAllText(Path.Combine(dir,"runtime-manifest.json"));
        var data=new JavaScriptSerializer().Deserialize<Manifest>(manifest);
        var records=data.files.FindAll(x=>x.path==key);
        Check(records.Count==1,"Unknown plugin: "+kit);
        using(var sha=SHA256.Create())
        using(var src=File.OpenRead(file)) {
            string hash=BitConverter.ToString(sha.ComputeHash(src)).Replace("-","");
            Check(hash.Equals(records[0].sha256,StringComparison.OrdinalIgnoreCase),"Plugin hash differs: "+kit);
        }
        var frameName=new Regex(@"^MacdowsMenuInline-8-([a-f0-9]{12})\.dll$");
        var frames=data.files.FindAll(x=>frameName.IsMatch(x.path));
        Check(frames.Count==1,"Expected one native x64 frame adapter");
        var payload=frames[0];
        string adapter=Path.Combine(dir,payload.path);
        X64(adapter);
        using(var sha=SHA256.Create())
        using(var src=File.OpenRead(adapter)) {
            string hash=BitConverter.ToString(sha.ComputeHash(src)).Replace("-","").ToLowerInvariant();
            Check(hash.Equals(payload.sha256,StringComparison.OrdinalIgnoreCase),"Frame hash differs");
            frameSpec=":frame-"+frameName.Match(payload.path).Groups[1].Value+"-"+hash;
        }
        return Path.Combine(dir,"host",kit);
    }
    // Preserve files with whitespace, quotes and trailing directory separators
    // when forwarding arguments through the Windows command line.
    static string Quote(string value) {
        var result=new StringBuilder("\"");
        int pending=0;
        foreach(char c in value) {
            if(c=='\\') { ++pending; continue; }
            result.Append('\\', c=='"' ? pending*2+1 : pending).Append(c);
            pending=0;
        }
        return result.Append('\\',pending*2).Append('"').ToString();
    }
    [STAThread]
    static int Main(string[] args) {
        bool check=args.Length>0 && args[0]=="--check";
        bool diagnostic=check || (args.Length>0 && args[0]=="--wait");
        int index=diagnostic ? 1 : 0;
        try {
            Check(args.Length==index+1 || (!check && args.Length>index+2 && args[index+1]=="--"),
                "Expected QtHost [--wait] program.exe [-- program arguments] or QtHost --check program.exe");
            string target=Path.GetFullPath(args[index]);
            Check(target.EndsWith(".exe",StringComparison.OrdinalIgnoreCase),"Expected a Windows program");
            bool titleOnly;
            string runtime=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"WindowChanger");
            if (!Directory.Exists(runtime)) runtime=Path.GetFullPath(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,".."));
            string frameSpec;
            string kit=Plugin(target,runtime,out titleOnly,out frameSpec);
            var start=new ProcessStartInfo(target) {
                UseShellExecute=false,WorkingDirectory=Path.GetDirectoryName(target),
                Arguments="-plugin WindowChangerTitle"+frameSpec+(titleOnly?"":" -plugin WindowChangerDock -plugin WindowChangerMdi")
            };
            for(int i=index+2;i<args.Length;i++) start.Arguments+=" "+Quote(args[i]);
            string prior=start.EnvironmentVariables["QT_PLUGIN_PATH"];
            start.EnvironmentVariables["QT_PLUGIN_PATH"]=kit+(String.IsNullOrEmpty(prior)?"":";"+prior);
            if(diagnostic) Console.WriteLine(kit+" | "+target+" "+start.Arguments);
            if(check) return 0;
            using(var child=Process.Start(start)) {
                if (!diagnostic) return 0;
                child.WaitForExit();
                return child.ExitCode;
            }
        } catch(Exception ex) {
            if(diagnostic) Console.Error.WriteLine(ex.Message);
            else MessageBox.Show(ex.Message,"WindowChanger Qt",MessageBoxButtons.OK,MessageBoxIcon.Warning);
            return 2;
        }
    }
}
