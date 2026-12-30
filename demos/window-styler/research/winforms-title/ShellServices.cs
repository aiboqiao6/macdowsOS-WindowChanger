using System;
using System.Collections.Generic;
using System.ComponentModel.Design;
using System.Drawing;
using System.Linq;
using System.Runtime.Remoting.Messaging;
using System.Runtime.Remoting.Proxies;
using System.Windows.Forms;
using Microsoft.Web.Management.Client;

// No server, saved connections or user preferences. The form builds its
// own UI, navigation controls, hierarchy and menu from the local library.
sealed class ShellServices : RealProxy
{
    readonly Dictionary<Guid,PreferencesStore> stores=new Dictionary<Guid,PreferencesStore>();
    ShellServices(Type type) : base(type) {}
    public override IMessage Invoke(IMessage message) {
        var call=(IMethodCallMessage)message;
        object value=null;
        switch(call.MethodName) {
        case "GetType": value=GetProxiedType(); break;
        case "GetPreferencesStore":
            var key=(Guid)call.Args[0];
            if(!stores.ContainsKey(key))
                stores.Add(key,(PreferencesStore)Activator.CreateInstance(typeof(PreferencesStore),true));
            value=stores[key];
            break;
        case "get_IsDirty": case "get_CanNavigateBack": case "get_CanNavigateForward":
        case "get_SupportsMultipleConnections": value=false; break;
        case "get_RegisteredConnections":
            value=Activator.CreateInstance(typeof(ConnectionInfoCollection),
                System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic |
                System.Reflection.BindingFlags.Public,null,new object[]{null},null);
            break;
        case "Navigate": value=false; break;
        case "get_CurrentItem": break;
        case "get_Connections": value=new List<Connection>().AsReadOnly(); break;
        case "get_History": value=new List<NavigationItem>().AsReadOnly(); break;
        default:
            if(!call.MethodName.StartsWith("add_") && !call.MethodName.StartsWith("remove_"))
                throw new NotSupportedException(call.MethodName);
            break;
        }
        return new ReturnMessage(value,null,0,call.LogicalCallContext,call);
    }
    public sealed class Container : ServiceContainer {
        readonly Dictionary<Type,object> offline = new Dictionary<Type,object>();
        public Container() {
            foreach(var type in new[]{typeof(INavigationService),typeof(IConnectionManager),typeof(IPreferencesService)})
                offline.Add(type,new ShellServices(type).GetTransparentProxy());
        }
        public override object GetService(Type type) {
            object service;
            return offline.TryGetValue(type,out service) ? service : base.GetService(type);
        }
    }
    public static Form Create(Container services) {
        var lib=typeof(PreferencesStore).Assembly;
        return (Form)Activator.CreateInstance(lib.GetType("Microsoft.Web.Management.Host.Shell.ShellMainForm",true),
            services,new Microsoft.Web.Management.Host.Shell.ShellComponents());
    }
}
