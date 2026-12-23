// Files, programs and folders for the Rwnd page. No window code in here, so it can be tested on its own.
using System;using System.Collections;using System.Collections.Generic;using System.Diagnostics;using System.IO;using System.Linq;
using System.Runtime.InteropServices;using System.Text;using System.Threading;using System.Threading.Tasks;using System.Web.Script.Serialization;
class Fail:Exception{public Fail(string c,string m):base(c+": "+m){}}
class Bridge{
  readonly Action<string> post;readonly Dictionary<int,Child> kids=new Dictionary<int,Child>();
  public Func<string,string> MapPath=p=>p;public Func<string,string[],string,ProcessStartInfo> MapSpawn;public Func<string,string,object> MapExec;
  public Func<string,object[],object> Window; // calls that belong to the window
  public Action<Action> Later=f=>f(); // file pickers wait for the person, so they open after the page's message is done with
  public readonly Preview Pre=new Preview();
  public static readonly bool Unix=Environment.OSVersion.Platform==PlatformID.Unix;
  static readonly UTF8Encoding U8=new UTF8Encoding(false);
  public Bridge(Action<string> post){this.post=post;ThreadPool.SetMinThreads(48,48);}
  public static JavaScriptSerializer Js(){return new JavaScriptSerializer{MaxJsonLength=int.MaxValue,RecursionLimit=64};}
  class Raw{public string S;public Raw(string s){S=s;}}
  static Dictionary<string,object> O(params object[] a){var d=new Dictionary<string,object>();for(int i=0;i<a.Length;i+=2)d[(string)a[i]]=a[i+1];return d;}
  public void Send(Dictionary<string,object> d){post(Js().Serialize(d));}
  void Reply(int id,object v){var r=v as Raw;if(r!=null)post("{\"k\":\"r\",\"id\":"+id+",\"v\":\""+r.S+"\"}");else Send(O("k","r","id",id,"v",v));}
  static string Why(Exception e){
    if(e is AggregateException&&e.InnerException!=null)e=e.InnerException;
    if(e is Fail)return e.Message;
    if(e is FileNotFoundException||e is DirectoryNotFoundException)return "ENOENT: "+e.Message;
    if(e is UnauthorizedAccessException)return "EACCES: "+e.Message;
    var w=e as System.ComponentModel.Win32Exception;if(w!=null)return (w.NativeErrorCode==2||w.NativeErrorCode==3?"ENOENT: ":w.NativeErrorCode==5?"EACCES: ":"EIO: ")+w.Message;
    int c=e is IOException?Marshal.GetHRForException(e)&0xffff:0;
    return (c==32||c==33?"EBUSY: ":c==80||c==183?"EEXIST: ":c==112||c==39?"ENOSPC: ":"EIO: ")+e.Message;}
  public void Handle(string json){
    var m=(Dictionary<string,object>)Js().DeserializeObject(json);int id=Convert.ToInt32(m["id"]);var op=(string)m["op"];var a=(object[])m["a"];
    if(op=="spawn"){Spawn(id,a);return;}
    if(op=="stdin"||op=="kill"){Child c;lock(kids)kids.TryGetValue(Convert.ToInt32(a[0]),out c);if(c==null){Send(O("k","r","id",id,"e","ESRCH: the program has already closed"));return;}
      if(op=="kill")Run(id,()=>{c.Started.Task.Wait();c.Kill();return true;});
      else{var s=(string)a[1];lock(c)c.Chain=c.Chain.ContinueWith(_=>Do(id,()=>{c.Write(s);return true;}));}return;}
    if(op.StartsWith("dlg.")){Later(()=>Do(id,()=>Window(op,a)));return;}
    if(op=="upd.swap"||op.StartsWith("win.")||op.StartsWith("app.")||op.StartsWith("key.")||op=="tray"){Do(id,()=>Window(op,a));return;}
    Run(id,()=>Call(op,a));}
  void Run(int id,Func<object> f){ThreadPool.QueueUserWorkItem(_=>Do(id,f));}
  void Do(int id,Func<object> f){object v;try{v=f();}catch(Exception e){Send(O("k","r","id",id,"e",Why(e)));return;}Reply(id,v);}
  string P(object o){var s=(string)o;if(string.IsNullOrEmpty(s))throw new Fail("EINVAL","no path was given");
    if(s=="~"||s.StartsWith("~/")||s.StartsWith("~\\"))s=Environment.GetFolderPath(Environment.SpecialFolder.UserProfile)+s.Substring(1);return MapPath(s);}
  static double Ms(DateTime t){return (t-new DateTime(1970,1,1,0,0,0,DateTimeKind.Utc)).TotalMilliseconds;}
  static byte[] Bytes(object d,object enc){return (string)enc=="base64"?Convert.FromBase64String((string)d):U8.GetBytes((string)d);}
  static byte[] ReadAll(string p){using(var f=new FileStream(p,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete))using(var m=new MemoryStream()){f.CopyTo(m);return m.ToArray();}}
  object Call(string op,object[] a){switch(op){
    case "fs.read":{var b=ReadAll(P(a[0]));if((string)a[1]=="base64")return new Raw(Convert.ToBase64String(b));int o=b.Length>2&&b[0]==0xEF&&b[1]==0xBB&&b[2]==0xBF?3:0;return U8.GetString(b,o,b.Length-o);}
    case "fs.write":case "fs.append":{var b=Bytes(a[1],a[2]);using(var f=new FileStream(P(a[0]),op=="fs.write"?FileMode.Create:FileMode.Append,FileAccess.Write,FileShare.Read|FileShare.Delete))f.Write(b,0,b.Length);return null;}
    case "fs.readdir":return new DirectoryInfo(P(a[0])).GetFileSystemInfos().Select(e=>O("name",e.Name,"isFile",e is FileInfo,"isDirectory",e is DirectoryInfo,"isSymbolicLink",(e.Attributes&FileAttributes.ReparsePoint)!=0)).ToArray();
    case "fs.stat":{var p=P(a[0]);bool d=Directory.Exists(p);if(!d&&!File.Exists(p))throw new Fail("ENOENT","no such file, "+p);FileSystemInfo i=d?(FileSystemInfo)new DirectoryInfo(p):new FileInfo(p);
      long n=0;if(!d){n=((FileInfo)i).Length;try{using(var f=new FileStream(p,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete))n=f.Length;}catch{}}
      return O("size",n,"mode",0,"mtimeMs",Ms(i.LastWriteTimeUtc),"ctimeMs",Ms(i.LastWriteTimeUtc),"birthtimeMs",Ms(i.CreationTimeUtc),"isFile",!d,"isDirectory",d,"isSymbolicLink",false);}
    case "fs.exists":{var p=P(a[0]);return File.Exists(p)||Directory.Exists(p);}
    case "fs.mkdir":Directory.CreateDirectory(P(a[0]));return null;
    case "fs.rm":{var p=P(a[0]);if(Directory.Exists(p)){for(int i=0;;i++)try{Directory.Delete(p,(bool)a[1]);break;}catch(IOException){if(i>=5||!(bool)a[1])throw;Thread.Sleep(120);}}else if(File.Exists(p))File.Delete(p);else if(!(bool)a[2])throw new Fail("ENOENT","no such file, "+p);return null;}
    case "fs.rename":{string f=P(a[0]),t=P(a[1]);if(!File.Exists(f)&&!Directory.Exists(f))throw new Fail("ENOENT","no such file, "+f);
      if(Unix){if(File.Exists(t))File.Delete(t);File.Move(f,t);}else if(!MoveFileExW(f,t,11))throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());return null;}
    case "fs.copy":File.Copy(P(a[0]),P(a[1]),true);return null;
    case "upd.find":return Updater.Find();
    case "upd.get":return Updater.Get(p=>Send(O("k","upd","d",p)));
    case "upd.file":return Updater.Take(P(a[0]));
    case "upd.done":return O("ver",Updater.Short(Updater.Now),"news",Updater.Done(),"back",Updater.Restored);
    case "pre.port":return Pre.Port;
    case "pre.next":return new Raw(Pre.Next(Convert.ToInt64(a[0])));
    case "sys.screens":return Screens.List();
    case "sys.mic":return Mic.Default();
    case "os.info":return O("platform","win32","arch","x64","homedir",Environment.GetFolderPath(Environment.SpecialFolder.UserProfile),"tmpdir",Path.GetTempPath(),"username",Environment.UserName,"cpus",Environment.ProcessorCount);
    case "exec":return MapExec!=null?MapExec((string)a[0],(string)a[1]):Exec((string)a[0],(string)a[1],Convert.ToInt32(a[2]),(string)a[3]);
    case "sh.open":{var p=P(a[0]);if(!File.Exists(p)&&!Directory.Exists(p))throw new Fail("ENOENT","no such file, "+p);
      if(new[]{".exe",".bat",".cmd",".com",".ps1",".vbs",".js",".msi",".scr",".lnk"}.Contains(Path.GetExtension(p).ToLowerInvariant()))throw new Fail("EPERM","programs can't be opened this way");
      using(Process.Start(new ProcessStartInfo(p){UseShellExecute=true})){}return null;}
    case "sh.show":{var p=P(a[0]).Replace('/','\\');using(Process.Start(new ProcessStartInfo("explorer.exe","/select,\""+p+"\""){UseShellExecute=false})){}return null;}
    case "sh.trash":{var p=P(a[0]);if(!File.Exists(p)&&!Directory.Exists(p))throw new Fail("ENOENT","no such file, "+p);if(Unix){File.Delete(p);return null;}
      var s=new SHFILEOP{wFunc=3,pFrom=Path.GetFullPath(p)+"\0\0",fFlags=0x40|0x10|0x4|0x400|0x4000};int r=SHFileOperationW(ref s);if(r!=0||s.aborted)throw new Fail("EIO","Windows could not move it to the Recycle Bin");return null;}
  }throw new Fail("EINVAL","unknown call "+op);}

  /* ---------- programs ---------- */
  public static string Quote(string s){if(s.Length>0&&s.IndexOfAny(new[]{' ','\t','\n','\v','"'})<0)return s;var b=new StringBuilder("\"");int n=0;
    foreach(char c in s){if(c=='\\'){n++;continue;}if(c=='"')b.Append('\\',n*2+1);else b.Append('\\',n);n=0;b.Append(c);}return b.Append('\\',n*2).Append('"').ToString();}
  static ProcessStartInfo Info(string f,string args,string cwd,bool pipes){var i=new ProcessStartInfo(f,args){UseShellExecute=false,CreateNoWindow=true,WorkingDirectory=cwd??Environment.GetFolderPath(Environment.SpecialFolder.UserProfile)};
    if(pipes){i.RedirectStandardInput=i.RedirectStandardOutput=i.RedirectStandardError=true;}return i;}
  static Thread Pump(Stream s,Action<string> got){var t=new Thread(()=>{var d=U8.GetDecoder();var b=new byte[16384];var c=new char[16385];try{int n;while((n=s.Read(b,0,b.Length))>0){int k=d.GetChars(b,0,n,c,0);if(k>0)got(new string(c,0,k));}}catch{}}){IsBackground=true};t.Start();return t;}
  static object Exec(string cmd,string input,int ms,string cwd){
    using(var p=new Process{StartInfo=Info("cmd.exe","/d /s /c \""+cmd+"\"",cwd,true)}){p.Start();StringBuilder o=new StringBuilder(),e=new StringBuilder();
      var t1=Pump(p.StandardOutput.BaseStream,s=>{lock(o)o.Append(s);});var t2=Pump(p.StandardError.BaseStream,s=>{lock(e)e.Append(s);});
      try{if(input!=null){var b=U8.GetBytes(input);p.StandardInput.BaseStream.Write(b,0,b.Length);p.StandardInput.BaseStream.Flush();}p.StandardInput.BaseStream.Close();}catch(IOException){}
      bool done=p.WaitForExit(ms>0?ms:-1);if(!done){Tree(p.Id);p.WaitForExit(3000);}
      // a program it started may still hold the pipes open, so don't wait on them for ever
      t1.Join(1500);t2.Join(1500);lock(o)lock(e)return O("stdout",o.ToString(),"stderr",e.ToString(),"code",done?(object)p.ExitCode:null,"signal",done?null:"SIGTERM","truncated",false);}}
  static void Tree(int pid){try{using(var k=Process.Start(Info("taskkill.exe","/PID "+pid+" /T /F",null,false)))k.WaitForExit(5000);}catch{}try{using(var p=Process.GetProcessById(pid))p.Kill();}catch{}}
  class Child{public Process Pr;public TaskCompletionSource<bool> Started=new TaskCompletionSource<bool>();public Task Chain;public bool Tool,Gone;
    public void Write(string s){Started.Task.Wait();if(Pr==null||!Tool)throw new Fail("ESRCH","the program has already closed");var o=Pr.StandardInput.BaseStream;if(s==null){o.Close();return;}var b=U8.GetBytes(s);o.Write(b,0,b.Length);o.Flush();}
    public void Kill(){if(Pr==null||Gone)return;if(Unix)try{Pr.Kill();}catch{}else Tree(Pr.Id);}}
  void Ev(int id,string ev,object d){Send(O("k","p","id",id,"ev",ev,"d",d));}
  void Spawn(int call,object[] a){int id=Convert.ToInt32(a[0]);var cmd=(string)a[1];var args=((object[])a[2]).Select(x=>(string)x).ToArray();var c=new Child();c.Chain=c.Started.Task;lock(kids)kids[id]=c;
    ThreadPool.QueueUserWorkItem(_=>{Process p=null;try{
        // helpers get pipes and close with Rwnd; anything else (Explorer, Shrnk) is opened and left alone
        var n=Path.GetFileNameWithoutExtension(cmd.Replace('\\','/')).ToLowerInvariant();c.Tool=n=="ffmpeg"||n=="ffprobe"||n=="powershell"||n=="msedge"||n=="chrome"||n=="curl";
        p=new Process{StartInfo=MapSpawn!=null?MapSpawn(cmd,args,(string)a[3]):Info(cmd,string.Join(" ",args.Select(Quote)),(string)a[3],c.Tool)};p.Start();if(c.Tool)Job.Add(p);}
      catch(Exception e){lock(kids)kids.Remove(id);c.Started.TrySetResult(false);Send(O("k","r","id",call,"e",Why(e)));Ev(id,"error",Why(e));return;}
      c.Pr=p;Thread t1=null,t2=null;if(c.Tool){t1=Pump(p.StandardOutput.BaseStream,s=>Ev(id,"out",s));t2=Pump(p.StandardError.BaseStream,s=>Ev(id,"err",s));}
      Reply(call,p.Id);c.Started.TrySetResult(true);
      new Thread(()=>{p.WaitForExit();c.Gone=true;if(t1!=null){t1.Join(3000);t2.Join(3000);}int code=0;try{code=p.ExitCode;}catch{}lock(kids)kids.Remove(id);Ev(id,"close",code);p.Dispose();}){IsBackground=true}.Start();});}

  [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]static extern bool MoveFileExW(string a,string b,int f);
  [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]struct SHFILEOP{public IntPtr hwnd;public uint wFunc;public string pFrom,pTo;public ushort fFlags;[MarshalAs(UnmanagedType.Bool)]public bool aborted;public IntPtr map;public string title;}
  [DllImport("shell32.dll",CharSet=CharSet.Unicode)]static extern int SHFileOperationW(ref SHFILEOP s);
}
// Windows closes everything in the job when Rwnd goes away, even after a crash, so no recorder is left running unseen
static class Job{static IntPtr h;
  [StructLayout(LayoutKind.Sequential)]struct Basic{public long a,b;public uint flags;public UIntPtr c,d;public uint e;public UIntPtr f;public uint g,h;}
  [StructLayout(LayoutKind.Sequential)]struct Ext{public Basic b;public ulong i0,i1,i2,i3,i4,i5;public UIntPtr m0,m1,m2,m3;}
  [DllImport("kernel32.dll",CharSet=CharSet.Unicode)]static extern IntPtr CreateJobObjectW(IntPtr a,string n);
  [DllImport("kernel32.dll")]static extern bool SetInformationJobObject(IntPtr j,int c,ref Ext e,int n);
  [DllImport("kernel32.dll")]static extern bool AssignProcessToJobObject(IntPtr j,IntPtr p);
  public static void Open(){if(Bridge.Unix)return;h=CreateJobObjectW(IntPtr.Zero,null);var e=new Ext();e.b.flags=0x2000;SetInformationJobObject(h,9,ref e,Marshal.SizeOf(typeof(Ext)));}
  public static void Add(Process p){if(h!=IntPtr.Zero)try{AssignProcessToJobObject(h,p.Handle);}catch{}}}
