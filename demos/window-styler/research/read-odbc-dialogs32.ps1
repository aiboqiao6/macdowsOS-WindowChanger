# Windows PowerShell x86. Read dialogs from the neutral resource module as data.
param([Parameter(Mandatory)][string]$Output)
$ErrorActionPreference='Stop'
if ([Environment]::Is64BitProcess -or ![Environment]::Is64BitOperatingSystem) {throw 'Use x86 Windows PowerShell on x64 Windows.'}
Add-Type -TypeDefinition @"
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
public static class DialogResourceLookup {
    delegate bool Visitor(IntPtr module,IntPtr type,IntPtr id,IntPtr state);
    [DllImport("kernel32", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern IntPtr LoadLibraryEx(string file,IntPtr reserved,uint flags);
    [DllImport("kernel32", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool EnumResourceNames(IntPtr module,IntPtr type,Visitor callback,IntPtr state);
    [DllImport("kernel32", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern IntPtr FindResource(IntPtr module,IntPtr id,IntPtr type);
    [DllImport("kernel32")] static extern IntPtr LoadResource(IntPtr module,IntPtr resource);
    [DllImport("kernel32")] static extern IntPtr LockResource(IntPtr data);
    [DllImport("kernel32")] static extern int SizeofResource(IntPtr module,IntPtr resource);
    [DllImport("kernel32")] static extern bool FreeLibrary(IntPtr module);
    public static string[] Hashes(string file) {
        IntPtr module=LoadLibraryEx(file,IntPtr.Zero,0x22);
        if (module==IntPtr.Zero) throw new Win32Exception();
        var hashes=new List<string>();
        try {
            bool complete=EnumResourceNames(module,(IntPtr)5,delegate(IntPtr m,IntPtr type,IntPtr id,IntPtr state) {
                IntPtr entry=FindResource(m,id,type);
                if (entry==IntPtr.Zero) return false;
                int n=SizeofResource(m,entry);
                if (n<=0 || n>16*1024*1024) return false;
                IntPtr ptr=LockResource(LoadResource(m,entry));
                if (ptr==IntPtr.Zero) return false;
                var raw=new byte[n];
                Marshal.Copy(ptr,raw,0,n);
                using(var hash=SHA256.Create())
                    hashes.Add(BitConverter.ToString(hash.ComputeHash(raw)).Replace("-","").ToLowerInvariant());
                return true;
            },IntPtr.Zero);
            if (!complete) throw new Win32Exception();
            return hashes.ToArray();
        } finally {FreeLibrary(module);}
    }
}
"@
$path=Join-Path $env:windir 'SysWOW64/odbcint.dll'
$hashes=@([DialogResourceLookup]::Hashes($path))
[ordered]@{module=$path;bits=[IntPtr]::Size*8;uiCulture=[Globalization.CultureInfo]::CurrentUICulture.Name;
    sha256=(Get-FileHash -LiteralPath $path).Hash;count=$hashes.Count;dialogHashes=$hashes;
    executedHost=$false} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $Output -Encoding UTF8
