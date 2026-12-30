using System;
using System.IO;
using System.Runtime.InteropServices;

class WiaSelection {
    [STAThread] static int Main() {
        using (var log=new StreamWriter(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"selection.log"))) {
            log.AutoFlush=true;
            try {
                var manager=Activator.CreateInstance(Type.GetTypeFromProgID("WIA.DeviceManager",true));
                int count=((dynamic)manager).DeviceInfos.Count;
                log.WriteLine("devices="+count);
                if(count!=0) return 2;
                dynamic dialog=Activator.CreateInstance(Type.GetTypeFromProgID("WIA.CommonDialog",true));
                var selected=dialog.ShowSelectDevice(0,true,false);
                log.WriteLine("selected="+(selected!=null));
                return selected==null?0:3;
            } catch(COMException ex) {
                log.WriteLine("HRESULT="+ex.ErrorCode.ToString("X8"));
                return 4;
            }
        }
    }
}
