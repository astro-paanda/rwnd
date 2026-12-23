// Finds, checks and swaps in a newer Rwnd.exe. The page can only ask for "the update": it never chooses the address.
using System;using System.Collections.Generic;using System.Diagnostics;using System.IO;using System.Linq;using System.Net;using System.Reflection;using System.Security.Cryptography;using System.Text;using System.Threading;using System.Web.Script.Serialization;
static class Updater{
  const string Repo="astro-paanda/rwnd";
  public static string Api="https://api.github.com/repos/"+Repo+"/releases/latest",From="https://github.com/"+Repo+"/releases/download/";
  public static string Exe=Assembly.GetEntryAssembly().Location,Home=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Rwnd");
  static string url,sum,notes="",ver="";static long size;static bool good;static readonly object one=new object();
  static string New{get{return Exe+".new";}}static string Old{get{return Exe+".old";}}static string News{get{return Path.Combine(Home,"updated.json");}}
  public static bool Restored;
  public static Version Now{get{return Assembly.GetEntryAssembly().GetName().Version;}}
  public static string Short(Version v){return v.Major+"."+v.Minor+(v.Build>0?"."+v.Build:"");}
  static Version Num(string s){Version v;if(!Version.TryParse((s??"").Trim().TrimStart('v','V'),out v))return new Version(0,0,0,0);return new Version(v.Major,v.Minor,Math.Max(0,v.Build),Math.Max(0,v.Revision));}
  static HttpWebRequest Ask(string u){ServicePointManager.SecurityProtocol|=SecurityProtocolType.Tls12;var r=(HttpWebRequest)WebRequest.Create(u);r.UserAgent="Rwnd/"+Now;r.Timeout=15000;r.ReadWriteTimeout=30000;return r;}
  // null: nothing newer
  public static object Find(){lock(one){good=false;url=null;string j;
    try{var r=Ask(Api);r.Accept="application/vnd.github+json";using(var a=r.GetResponse())using(var s=new StreamReader(a.GetResponseStream(),Encoding.UTF8))j=s.ReadToEnd();}
    catch(WebException e){var h=e.Response as HttpWebResponse;if(h!=null&&(int)h.StatusCode==404)throw new Fail("ENOENT","No updates have been put online yet.");if(h!=null&&((int)h.StatusCode==403||(int)h.StatusCode==429))throw new Fail("EAGAIN","GitHub is busy. Try again in an hour.");throw new Fail("EIO","Rwnd couldn't reach GitHub. Check your internet connection.");}
    var d=(Dictionary<string,object>)new JavaScriptSerializer{MaxJsonLength=int.MaxValue}.DeserializeObject(j);var v=Num(d["tag_name"] as string);if(v<=Now)return null;
    foreach(Dictionary<string,object> f in (object[])d["assets"])if((string)f["name"]=="Rwnd.exe"){url=(string)f["browser_download_url"];size=Convert.ToInt64(f["size"]);object g;sum=f.TryGetValue("digest",out g)?g as string:null;}
    if(url==null)return null; // the release is still being built
    if(!url.StartsWith(From,StringComparison.OrdinalIgnoreCase)){url=null;throw new Fail("EPERM","The update came from an unexpected address, so Rwnd ignored it.");}
    ver=Short(v);notes=(d["body"] as string)??"";return new Dictionary<string,object>{{"ver",ver},{"notes",notes},{"size",size}};}}
  public static object Get(Action<int> pct){lock(one){if(url==null)throw new Fail("EINVAL","Check for updates first.");good=false;
    using(var h=SHA256.Create()){Stream o;try{o=new FileStream(New,FileMode.Create,FileAccess.Write,FileShare.None);}catch(UnauthorizedAccessException){throw Folder();}
      try{using(o)using(var a=Ask(url).GetResponse())using(var s=a.GetResponseStream()){var b=new byte[65536];int n,was=-1;long t=0;while((n=s.Read(b,0,b.Length))>0){o.Write(b,0,n);h.TransformBlock(b,0,n,null,0);t+=n;if(t>size)break;int p=(int)(t*100/Math.Max(1,size));if(p!=was)pct(was=p);}h.TransformFinalBlock(b,0,0);
          if(t!=size)throw new Fail("EIO","The download was cut short. Try again.");}}
      catch(Exception e){Drop(New);if(e is Fail)throw;throw new Fail("EIO","The download stopped. Try again. "+e.Message);}
      var got="sha256:"+BitConverter.ToString(h.Hash).Replace("-","").ToLowerInvariant();if(string.IsNullOrEmpty(sum)||got!=sum.ToLowerInvariant()){Drop(New);throw new Fail("EIO","The download didn't match what was released, so Rwnd threw it away. Try again.");}}
    return Check();}}
  public static object Take(string file){lock(one){notes="";if(string.Equals(Path.GetFullPath(file),Path.GetFullPath(Exe),StringComparison.OrdinalIgnoreCase))throw new Fail("EINVAL","That's the Rwnd you're using now.");
    try{File.Copy(file,New,true);}catch(UnauthorizedAccessException){throw Folder();}return Check();}}
  static Fail Folder(){return new Fail("EACCES","Rwnd can't replace itself in this folder. Move Rwnd.exe somewhere like Documents, open it from there and try again.");}
  static object Check(){try{var b=new byte[2];using(var f=File.OpenRead(New))f.Read(b,0,2);var i=FileVersionInfo.GetVersionInfo(New);if(b[0]!='M'||b[1]!='Z'||(i.ProductName??"").Trim()!="Rwnd")throw new Fail("EINVAL","That file isn't Rwnd.");
      var v=Num(i.FileVersion);if(v<=Now)throw new Fail("EINVAL",v==Now?"That's the version you already have.":"That's an older version ("+Short(v)+") than the one you have.");ver=Short(v);good=true;return ver;}
    catch{Drop(New);throw;}}
  static void Drop(string f){for(int i=0;i<20;i++)try{if(File.Exists(f))File.Delete(f);return;}catch{Thread.Sleep(150);}}
  // Windows lets a running program be renamed, so the old one steps aside and the new one takes its name
  public static void Swap(){lock(one){if(!good||!File.Exists(New))throw new Fail("EINVAL","The update isn't ready yet.");Drop(Old);File.Move(Exe,Old);
    try{File.Move(New,Exe);Directory.CreateDirectory(Home);File.WriteAllText(News,new JavaScriptSerializer().Serialize(new Dictionary<string,object>{{"ver",ver},{"from",Short(Now)},{"notes",notes}}));Run("--updated "+Process.GetCurrentProcess().Id);}
    catch{if(File.Exists(Old)){Drop(Exe);File.Move(Old,Exe);}throw;}good=false;}}
  static void Run(string a){using(Process.Start(new ProcessStartInfo(Exe,a){UseShellExecute=false,WorkingDirectory=Path.GetDirectoryName(Exe)})){}}
  // the new copy waits for the one it replaces to finish
  public static void WaitFor(string[] a){int i=Array.IndexOf(a,"--updated"),p;if(i<0||i+1>=a.Length||!int.TryParse(a[i+1],out p))return;try{using(var o=Process.GetProcessById(p))o.WaitForExit(30000);}catch(ArgumentException){}}
  // called once the window works: only now is the old version thrown away
  public static object Done(){Drop(Old);try{if(!File.Exists(News))return null;var t=File.ReadAllText(News);File.Delete(News);return new JavaScriptSerializer().DeserializeObject(t);}catch{return null;}}
  // the new version could not start, so the one that worked goes back
  public static bool Back(){if(!File.Exists(Old))return false;try{var bad=Exe+".bad";Drop(bad);File.Move(Exe,bad);File.Move(Old,Exe);Drop(News);Run("--back "+Process.GetCurrentProcess().Id);return true;}catch{return false;}}
  public static bool WentBack(string[] a){int i=Array.IndexOf(a,"--back"),p;if(i<0)return false;if(i+1<a.Length&&int.TryParse(a[i+1],out p))try{using(var o=Process.GetProcessById(p))o.WaitForExit(30000);}catch(ArgumentException){}Drop(Exe+".bad");return Restored=true;}
}
