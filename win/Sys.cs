// Live preview feed, monitors, the default microphone. No window code, so it can be tested on its own.
using System;using System.Collections.Generic;using System.Net;using System.Net.Sockets;using System.Runtime.InteropServices;using System.Text;using System.Threading;
class Preview{ // FFmpeg sends JPEGs here over a local connection; the page asks for the newest one when it's ready to draw
  readonly TcpListener l=new TcpListener(IPAddress.Loopback,0);readonly object k=new object();byte[] pic;long n;public int Port;
  public Preview(){l.Start();Port=((IPEndPoint)l.LocalEndpoint).Port;new Thread(()=>{while(true)try{var c=l.AcceptTcpClient();new Thread(()=>{try{Read(c);}catch{}finally{c.Close();}}){IsBackground=true}.Start();}catch{Thread.Sleep(200);}}){IsBackground=true}.Start();}
  void Read(TcpClient c){c.ReceiveBufferSize=1<<20;var s=c.GetStream();var b=new byte[1<<18];var f=new System.IO.MemoryStream();int r,last=0;bool on=false;
    while((r=s.Read(b,0,b.Length))>0){int from=0;for(int i=0;i<r;i++){int x=b[i];
        if(!on){if(last==0xFF&&x==0xD8){on=true;f.SetLength(0);f.WriteByte(0xFF);from=i;}}
        else if(last==0xFF&&x==0xD9){f.Write(b,from,i+1-from);on=false;lock(k){pic=f.ToArray();n++;Monitor.PulseAll(k);}}
        last=x;}
      if(on)f.Write(b,from,r-from);if(f.Length>64<<20){on=false;f.SetLength(0);}}}
  // waits up to a second for a picture newer than the one the page has
  public string Next(long have){lock(k){if(n==have)Monitor.Wait(k,1000);return n==have||pic==null?"":n+"|"+Convert.ToBase64String(pic);}}
  public void Clear(){lock(k){pic=null;}}}
static class Screens{
  [DllImport("dxgi.dll")]static extern int CreateDXGIFactory1(ref Guid g,out IntPtr f);
  [UnmanagedFunctionPointer(CallingConvention.StdCall)]delegate int EnumD(IntPtr t,uint i,out IntPtr o);[UnmanagedFunctionPointer(CallingConvention.StdCall)]delegate int DescD(IntPtr t,IntPtr d);[UnmanagedFunctionPointer(CallingConvention.StdCall)]delegate uint RelD(IntPtr t);
  static T V<T>(IntPtr o,int n){return (T)(object)Marshal.GetDelegateForFunctionPointer(Marshal.ReadIntPtr(Marshal.ReadIntPtr(o),n*IntPtr.Size),typeof(T));}
  [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]struct DEVMODE{[MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)]public string n;public short a,b,size,c;public int d,x,y,o,p;public short e,f,g,h,i;[MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)]public string m;public short j;public int bpp,w,hh,fl,hz,k1,k2,k3,k4,k5,k6,k7,k8;}
  [DllImport("user32.dll",CharSet=CharSet.Unicode)]static extern bool EnumDisplaySettingsW(string d,int m,ref DEVMODE v);
  [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]struct DD{public int cb;[MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)]public string n;[MarshalAs(UnmanagedType.ByValTStr,SizeConst=128)]public string s;public int f;[MarshalAs(UnmanagedType.ByValTStr,SizeConst=128)]public string id,key;}
  [DllImport("user32.dll",CharSet=CharSet.Unicode)]static extern bool EnumDisplayDevicesW(string d,uint i,ref DD v,uint f);
  // the same order FFmpeg's screen capture uses, so screen 1 here is screen 1 there
  public static object[] List(){object[] l=null;try{l=Cards();}catch{}return l!=null&&l.Length>0?l:Plain();}
  // when the graphics driver won't say, Windows itself still knows its monitors
  delegate bool MonD(IntPtr m,IntPtr dc,IntPtr r,IntPtr p);[DllImport("user32.dll")]static extern bool EnumDisplayMonitors(IntPtr d,IntPtr c,MonD f,IntPtr p);
  [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]struct MI{public int cb,l,t,r,b,wl,wt,wr,wb,f;[MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)]public string dev;}
  [DllImport("user32.dll",CharSet=CharSet.Unicode)]static extern bool GetMonitorInfoW(IntPtr m,ref MI i);
  static object[] Plain(){var L=new List<object>();EnumDisplayMonitors(IntPtr.Zero,IntPtr.Zero,(m,c,q,p)=>{var i=new MI{cb=Marshal.SizeOf(typeof(MI))};if(GetMonitorInfoW(m,ref i))L.Add(new Dictionary<string,object>{{"a",0},{"i",L.Count},{"card",""},{"dev",i.dev},{"name",""},{"x",i.l},{"y",i.t},{"w",i.r-i.l},{"h",i.b-i.t},{"hz",0},{"main",(i.f&1)!=0},{"mon",m.ToInt64().ToString()}});return true;},IntPtr.Zero);return L.ToArray();}
  static object[] Cards(){var L=new List<object>();var g=new Guid("770aae78-f26f-4dba-a829-253c83d1b387");IntPtr f;if(CreateDXGIFactory1(ref g,out f)!=0)return L.ToArray();var b=Marshal.AllocHGlobal(512);
    for(uint a=0;a<8;a++){IntPtr ad;if(V<EnumD>(f,7)(f,a,out ad)!=0)break;V<DescD>(ad,8)(ad,b);var card=Marshal.PtrToStringUni(b);
      for(uint i=0;i<12;i++){IntPtr o;if(V<EnumD>(ad,7)(ad,i,out o)!=0)break;if(V<DescD>(o,7)(o,b)==0){var dev=Marshal.PtrToStringUni(b);int x=Marshal.ReadInt32(b,64),y=Marshal.ReadInt32(b,68),r=Marshal.ReadInt32(b,72),t=Marshal.ReadInt32(b,76);
          var dm=new DEVMODE{size=(short)Marshal.SizeOf(typeof(DEVMODE))};int hz=EnumDisplaySettingsW(dev,-1,ref dm)?dm.hz:0;var dd=new DD{cb=Marshal.SizeOf(typeof(DD))};var name=EnumDisplayDevicesW(dev,0,ref dd,0)?dd.s:"";
          if(Marshal.ReadInt32(b,80)!=0)L.Add(new Dictionary<string,object>{{"a",a},{"i",i},{"card",card},{"dev",dev},{"name",name},{"x",x},{"y",y},{"w",r-x},{"h",t-y},{"hz",hz},{"main",x==0&&y==0},{"mon",Marshal.ReadIntPtr(b,88).ToInt64().ToString()}});}
        V<RelD>(o,2)(o);}
      V<RelD>(ad,2)(ad);}
    V<RelD>(f,2)(f);Marshal.FreeHGlobal(b);return L.ToArray();}}
static class Mic{
  [ComImport,Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")]class Enumr{}
  [ComImport,Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]interface IEnumr{[PreserveSig]int All(int f,int m,out IntPtr c);[PreserveSig]int Def(int f,int r,out IDev d);}
  [ComImport,Guid("D666063F-1587-4E43-81F1-B948E807363F"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]interface IDev{[PreserveSig]int Act(ref Guid g,int c,IntPtr p,out IntPtr o);[PreserveSig]int Store(int a,out IStore s);}
  [ComImport,Guid("886d8eeb-8cf2-4446-8d02-cdba1dbdcf99"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]interface IStore{[PreserveSig]int Count(out int n);[PreserveSig]int At(int i,out Key k);[PreserveSig]int Get(ref Key k,out Var v);}
  [StructLayout(LayoutKind.Sequential,Pack=4)]struct Key{public Guid g;public int id;}[StructLayout(LayoutKind.Sequential)]struct Var{public short t,a,b,c;public IntPtr p,q;}
  public static string Default(){try{IDev d;if(((IEnumr)new Enumr()).Def(1,0,out d)!=0)return "";IStore s;if(d.Store(0,out s)!=0)return "";var k=new Key{g=new Guid("a45c254e-df1c-4efd-8020-67d146a850e0"),id=14};Var v;return s.Get(ref k,out v)==0&&v.t==31?Marshal.PtrToStringUni(v.p):"";}catch{return "";}}}
