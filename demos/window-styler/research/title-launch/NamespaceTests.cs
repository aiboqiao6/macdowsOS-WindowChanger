using System;
using System.IO;
internal static class NamespaceTests {
    static int Main() {
        var dir = Environment.GetFolderPath(Environment.SpecialFolder.Programs);
        var sample = Path.Combine(dir,"sample.lnk");
        if (!TitleLaunch.NamespaceCommand(sample,"Native action","",4) ||
            !TitleLaunch.NamespaceCommand(sample,"Local panel","",36)) return 1;
        if (TitleLaunch.NamespaceCommand(sample,"shell:AppsFolder","",4) ||
            TitleLaunch.NamespaceCommand(sample,"Native action","extra",4) ||
            TitleLaunch.NamespaceCommand(sample,"folder","",0x20000004) ||
            TitleLaunch.NamespaceCommand(sample,"file","",0x40000004) ||
            TitleLaunch.NamespaceCommand(sample,"https://example.invalid","",4) ||
            TitleLaunch.NamespaceCommand(sample,"No flags","",0) ||
            TitleLaunch.NamespaceCommand(dir+"-other/a.lnk","Link","",4) ||
            TitleLaunch.NamespaceCommand(Path.Combine(dir,"..","other.lnk"),"Link","",4) ||
            TitleLaunch.NamespaceCommand(sample,"","",4)) return 2;
        Console.WriteLine("PASS 9 invalid, 2 valid namespace commands");
        return 0;
    }
}
