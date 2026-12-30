// Build with title-launch.cs and /main:TitleAliasTests. Accept optional
// local system path, AUMID and installed package image for integration.
using System;
using System.IO;
using System.Text;

static class TitleAliasTests {
    static int passed;
    static void Expect(bool ok,string label) {
        if (!ok) throw new InvalidOperationException(label);
        Console.WriteLine("PASS "+label);
        ++passed;
    }
    static byte[] Record(string family,string id,string file) {
        var body=Encoding.Unicode.GetBytes(family+"\0"+id+"\0"+file+"\0"+"0\0");
        var data=new byte[12+body.Length];
        BitConverter.GetBytes(0x8000001bu).CopyTo(data,0);
        BitConverter.GetBytes((ushort)(data.Length-8)).CopyTo(data,4);
        data[8]=3;
        body.CopyTo(data,12);
        return data;
    }
    static void Main(string[] args) {
        var data=Record("Sample_test","Sample_test!App",@"C:\Temp\sample.exe");
        Expect(TitleLaunch.SystemAlias(Path.Combine(Path.GetTempPath(),"sample.exe"))==null,"ordinary folder");
        Expect(TitleLaunch.SystemAlias(Path.Combine(Environment.SystemDirectory,"sample.txt"))==null,"other extension");
        Expect(TitleLaunch.AliasIdentity(null,0,"sample.exe")==null,"missing data");
        Expect(TitleLaunch.AliasIdentity(data,data.Length+1,"sample.exe")==null,"overflow");
        for (int n=0;n<data.Length;n++)
            if (TitleLaunch.AliasIdentity(data,n,"sample.exe")!=null) throw new Exception("short record");
        Expect(TitleLaunch.AliasIdentity(data,data.Length,"sample.exe")==null,"outside package");
        if (args.Length==3) {
            string leaf=Path.GetFileName(args[0]),id=args[1],family=id.Split('!')[0],file=args[2];
            data=Record(family,id,file);
            Expect(TitleLaunch.AliasIdentity(data,data.Length,leaf)=="aumid:"+id,"registered alias");
            Expect(TitleLaunch.SystemAlias(args[0])=="aumid:"+id,"system link");
            Expect(TitleLaunch.AliasIdentity(data,data.Length,"other.exe")==null,"different image");
            foreach (int index in new int[]{0,4,8,12,data.Length-4,data.Length-1}) {
                data[index]^=1;
                Expect(TitleLaunch.AliasIdentity(data,data.Length,leaf)==null,"invalid field "+index);
                data[index]^=1;
            }
            var other=Record(family,family+"!Other",file);
            Expect(TitleLaunch.AliasIdentity(other,other.Length,leaf)==null,"different application");
            var path=Record(family,id,Path.Combine(Path.GetDirectoryName(file),"..",leaf));
            Expect(TitleLaunch.AliasIdentity(path,path.Length,leaf)==null,"non-canonical path");
        }
        Console.WriteLine("checks="+passed);
    }
}
