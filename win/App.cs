using System;using System.Collections.Generic;using System.Diagnostics;using System.Drawing;using System.IO;using System.Reflection;using System.Runtime.InteropServices;using System.Text;using System.Threading;using System.Threading.Tasks;using System.Windows.Forms;
using Microsoft.Web.WebView2.Core;using Microsoft.Web.WebView2.WinForms;
[assembly:AssemblyTitle("Rwnd")][assembly:AssemblyProduct("Rwnd")][assembly:AssemblyVersion("@VERSION@.0")][assembly:AssemblyFileVersion("@VERSION@.0")]
[assembly:System.Runtime.Versioning.TargetFramework(".NETFramework,Version=v4.8")]
static class Program{
  public static readonly string Home=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"Rwnd");
  public static int ShowMsg;
  public static byte[] Res(string n){using(var s=typeof(Program).Assembly.GetManifestResourceStream(n)){if(s==null)return null;var b=new byte[s.Length];int o=0;while(o<b.Length)o+=s.Read(b,o,b.Length-o);return b;}}
  public static void Log(object e){try{Directory.CreateDirectory(Home);File.AppendAllText(Path.Combine(Home,"errors.txt"),DateTime.Now+"\r\n"+e+"\r\n\r\n");}catch{}}
  public static bool Quiet;public static string[] Args;
  [STAThread]static void Main(string[] args){Quiet=Array.IndexOf(args,"--tray")>=0;Args=args;
    var got=new Dictionary<string,Assembly>();AppDomain.CurrentDomain.AssemblyResolve+=(s,e)=>{var n=new AssemblyName(e.Name).Name;lock(got){Assembly x;if(got.TryGetValue(n,out x))return x;var b=Res(n+".dll");return got[n]=b==null?null:Assembly.Load(b);}};
    Prep();ShowMsg=RegisterWindowMessageW("Rwnd.Show");bool first;
    using(var m=new Mutex(true,"Rwnd.App",out first)){
      if(!first){if(!Quiet)PostMessageW((IntPtr)0xffff,ShowMsg,IntPtr.Zero,IntPtr.Zero);return;}
      Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException);Application.ThreadException+=(s,e)=>Log(e.Exception);AppDomain.CurrentDomain.UnhandledException+=(s,e)=>Log(e.ExceptionObject);
      Application.EnableVisualStyles();Application.SetCompatibleTextRenderingDefault(false);Start();GC.KeepAlive(m);}}
  static void Prep(){Updater.WaitFor(Args);Updater.WentBack(Args);}
  static void Start(){ // kept apart so the web view files are found before this is compiled
    try{var bin=Path.Combine(Home,"bin");Directory.CreateDirectory(bin);var f=Path.Combine(bin,"WebView2Loader.dll");var b=Res("WebView2Loader.dll");
      if(!File.Exists(f)||new FileInfo(f).Length!=b.Length)File.WriteAllBytes(f,b);CoreWebView2Environment.SetLoaderDllFolderPath(bin);
      Job.Open();Application.Run(new Main_());}
    catch(Exception e){Log(e);if(Updater.Back())return;MessageBox.Show("Rwnd could not start.\n\n"+e.Message+"\n\nDetails are in "+Path.Combine(Home,"errors.txt"),"Rwnd",MessageBoxButtons.OK,MessageBoxIcon.Error);}}
  [DllImport("user32.dll",CharSet=CharSet.Unicode)]static extern int RegisterWindowMessageW(string s);
  [DllImport("user32.dll")]static extern bool PostMessageW(IntPtr h,int m,IntPtr a,IntPtr b);
}
class Main_:Form{
  const string Url="https://rwnd.local/";readonly WebView2 web=new WebView2();readonly Bridge br;NotifyIcon tray;string trayPic;Icon trayIcon;readonly Dictionary<int,string> hot=new Dictionary<int,string>();int hotN;
  int closing;bool ready;readonly string place=Path.Combine(Program.Home,"window.txt");
  public Main_(){
    if(Program.Quiet)Opacity=0;Text="Rwnd";BackColor=Color.FromArgb(17,17,19);try{Icon=plain=new Icon(new MemoryStream(Program.Res("rwnd.ico")));}catch{}
    AutoScaleMode=AutoScaleMode.None;float k;using(var g=Graphics.FromHwnd(IntPtr.Zero))k=g.DpiX/96f;MinimumSize=new Size((int)(420*k),(int)(400*k));StartPosition=FormStartPosition.CenterScreen;
    var wa=Screen.PrimaryScreen.WorkingArea;Size=new Size(Math.Min((int)(1440*k),wa.Width),Math.Min((int)(900*k),wa.Height));
    try{var p=Array.ConvertAll(File.ReadAllText(place).Split(' '),int.Parse);var r=new Rectangle(p[0],p[1],p[2],p[3]);foreach(var s in Screen.AllScreens)if(s.WorkingArea.IntersectsWith(Rectangle.Inflate(r,-60,-60))){StartPosition=FormStartPosition.Manual;Bounds=r;if(p[4]==1)WindowState=FormWindowState.Maximized;break;}}catch{}
    web.Dock=DockStyle.Fill;web.DefaultBackgroundColor=BackColor;Controls.Add(web);
    br=new Bridge(Post){Window=Call,Later=f=>BeginInvoke(f)};web.AllowExternalDrop=true;Load+=async(s,e)=>{try{await Open();if(Program.Quiet){Hide();Opacity=1;}}catch(WebView2RuntimeNotFoundException x){Program.Log(x);
        if(MessageBox.Show(this,"Rwnd needs Microsoft Edge WebView2, a free part of Windows that is missing on this PC.\n\nOpen Microsoft's download page?","Rwnd",MessageBoxButtons.YesNo,MessageBoxIcon.Information)==DialogResult.Yes)Browse("https://go.microsoft.com/fwlink/p/?LinkId=2124703");closing=9;Close();}
      catch(Exception x){Program.Log(x);if(Updater.Back()){closing=9;Close();return;}MessageBox.Show(this,"Rwnd could not open its window.\n\n"+x.Message,"Rwnd",MessageBoxButtons.OK,MessageBoxIcon.Error);closing=9;Close();}};}
  async Task Open(){
    // keep working at full speed while a game covers the window
    var o=new CoreWebView2EnvironmentOptions("--disable-background-timer-throttling --disable-renderer-backgrounding --disable-backgrounding-occluded-windows --disable-features=IntensiveWakeUpThrottling,CalculateNativeWinOcclusion --autoplay-policy=no-user-gesture-required");
    var env=await CoreWebView2Environment.CreateAsync(null,Path.Combine(Program.Home,"web"),o);await web.EnsureCoreWebView2Async(env);
    var c=web.CoreWebView2;c.Settings.AreBrowserAcceleratorKeysEnabled=false;c.Settings.IsStatusBarEnabled=false;c.Settings.IsZoomControlEnabled=false;c.Settings.IsPasswordAutosaveEnabled=false;c.Settings.IsGeneralAutofillEnabled=false;
    c.AddWebResourceRequestedFilter(Url+"*",CoreWebView2WebResourceContext.All);
    c.WebResourceRequested+=(s,e)=>{bool page=e.Request.Uri==Url;e.Response=page?env.CreateWebResourceResponse(new MemoryStream(Program.Res("index.html")),200,"OK","Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store"):env.CreateWebResourceResponse(new MemoryStream(),404,"Not Found","");};
    c.NavigationStarting+=(s,e)=>{if(e.Uri!=Url&&!e.Uri.StartsWith(Url+"#")){e.Cancel=true;Browse(e.Uri);}};
    c.NewWindowRequested+=(s,e)=>{e.Handled=true;Browse(e.Uri);};
    c.WebMessageReceived+=(s,e)=>{if(!e.Source.StartsWith(Url))return;try{
        // files dragged in from Explorer: the page can only see their names, so their locations are read here
        if(e.AdditionalObjects.Count>0){var L=new List<string>();foreach(var ao in e.AdditionalObjects){var f=ao as CoreWebView2File;if(f!=null)L.Add(f.Path);}Say("drop",L.ToArray());return;}br.Handle(e.TryGetWebMessageAsString());}catch(Exception x){Program.Log(x);}};
    c.ProcessFailed+=(s,e)=>{Program.Log("Web view: "+e.ProcessFailedKind);if(e.ProcessFailedKind==CoreWebView2ProcessFailedKind.RenderProcessExited)c.Reload();else if(e.ProcessFailedKind==CoreWebView2ProcessFailedKind.BrowserProcessExited){MessageBox.Show(this,"The Rwnd window stopped working and has to close. Anything that was recording can be recovered when you open it again.","Rwnd");closing=9;Close();}};
    await c.AddScriptToExecuteOnDocumentCreatedAsync(Encoding.UTF8.GetString(Program.Res("shim.js")));c.NavigationCompleted+=(s,e)=>ready=true;c.Navigate(Url);}
  static void Browse(string u){Uri x;if(Uri.TryCreate(u,UriKind.Absolute,out x)&&(x.Scheme=="https"||x.Scheme=="http"))try{using(Process.Start(new ProcessStartInfo(x.AbsoluteUri){UseShellExecute=true})){}}catch(Exception e){Program.Log(e);}}
  void Post(string json){try{BeginInvoke((Action)(()=>{try{if(web.CoreWebView2!=null)web.CoreWebView2.PostWebMessageAsJson(json);}catch(Exception){}}));}catch(InvalidOperationException){}}
  void Say(string k,object d){br.Send(new Dictionary<string,object>{{"k",k},{"d",d}});}
  public void Front(){if(Opacity<1)Opacity=1;if(WindowState==FormWindowState.Minimized)ShowWindow(Handle,9);Show();Activate();SetForegroundWindow(Handle);}

  object Call(string op,object[] a){switch(op){
    case "win.show":Front();return null;
    case "win.tone":{int r=Convert.ToInt32(a[0]),g=Convert.ToInt32(a[1]),b=Convert.ToInt32(a[2]);BackColor=Color.FromArgb(r,g,b);web.DefaultBackgroundColor=BackColor;int dark=r*3+g*6+b<1280?1:0,cap=r|g<<8|b<<16;try{DwmSetWindowAttribute(Handle,20,ref dark,4);DwmSetWindowAttribute(Handle,35,ref cap,4);}catch{}return null;}
    case "upd.swap":Updater.Swap();closing=9;BeginInvoke((Action)Close);return null;
    case "app.bye":if(closing==1){closing=9;BeginInvoke((Action)Close);}return null;
    case "key.off":foreach(var i in hot.Keys)UnregisterHotKey(Handle,i);hot.Clear();return null;
    case "key.on":{uint mod=0x4000;Keys key=Keys.None;foreach(var t in ((string)a[0]).Split('+'))switch(t.ToLowerInvariant()){case "ctrl":case "control":case "cmdorctrl":case "commandorcontrol":mod|=2;break;case "alt":mod|=1;break;case "shift":mod|=4;break;case "super":case "meta":mod|=8;break;
        default:Keys q;var n=t.Length==1&&char.IsDigit(t[0])?"D"+t:t.StartsWith("num",StringComparison.OrdinalIgnoreCase)&&t.Length==4?"NumPad"+t[3]:t;if(!Enum.TryParse(n,true,out q))return false;key=q;break;}
      if(key==Keys.None||!RegisterHotKey(Handle,++hotN,mod,(uint)key))return false;hot[hotN]=(string)a[0];return true;}
    case "win.opts":{var d=(Dictionary<string,object>)a[0];Func<string,bool> on=n=>d.ContainsKey(n)&&d[n] is bool&&(bool)d[n];TopMost=on("top");closeTray=on("closeTray");minTray=on("minTray");
      try{using(var k=Microsoft.Win32.Registry.CurrentUser.CreateSubKey(@"Software\Microsoft\Windows\CurrentVersion\Run")){if(on("boot"))k.SetValue("Rwnd","\""+Application.ExecutablePath+"\" --tray");else if(k.GetValue("Rwnd")!=null)k.DeleteValue("Rwnd",false);}}catch(Exception x){throw new Fail("EACCES","Windows did not let Rwnd change what starts with your PC. "+x.Message);}return null;}
    case "win.awake":SetThreadExecutionState((bool)a[0]?0x80000003u:0x80000000u);return null;
    case "win.toast":return Note.Show((string)a[0],(string)a[1],(bool)a[2]);
    case "win.dot":Note.Dot((bool)a[0]);return null;
    case "win.red":{red=(bool)a[0];Icon=red&&trayIcon!=null?trayIcon:plain;return null;}
    case "win.full":{bool f=(bool)a[0];if(f==(FormBorderStyle==FormBorderStyle.None))return f;if(f){wasMax=WindowState==FormWindowState.Maximized;WindowState=FormWindowState.Normal;FormBorderStyle=FormBorderStyle.None;WindowState=FormWindowState.Maximized;}else{FormBorderStyle=FormBorderStyle.Sizable;WindowState=wasMax?FormWindowState.Maximized:FormWindowState.Normal;}return f;}
    case "win.copyFiles":{var L=new System.Collections.Specialized.StringCollection();foreach(var x in (object[])a[0])L.Add((string)x);Clipboard.SetFileDropList(L);return null;}
    case "win.copyText":Clipboard.SetText((string)a[0]);return null;
    case "dlg.folder":return Pick.Folder(Handle,(string)a[0],(string)a[1]);
    case "dlg.open":using(var x=new OpenFileDialog{Title=(string)a[0],Filter=(string)a[1],CheckFileExists=true,RestoreDirectory=true}){Start(x,(string)a[2]);return x.ShowDialog(this)==DialogResult.OK?x.FileName:"";}
    case "dlg.save":using(var x=new SaveFileDialog{Title=(string)a[0],Filter=(string)a[1],OverwritePrompt=true,RestoreDirectory=true}){Start(x,(string)a[2]);return x.ShowDialog(this)==DialogResult.OK?x.FileName:"";}
    case "tray":Tray((string)a[0],(string)a[1],(object[])a[2]);return true;}
    throw new Fail("EINVAL","unknown call "+op);}
  static void Start(FileDialog x,string p){try{if(string.IsNullOrEmpty(p))return;if(Directory.Exists(p))x.InitialDirectory=p;else{var d=Path.GetDirectoryName(p);if(Directory.Exists(d))x.InitialDirectory=d;x.FileName=Path.GetFileName(p);}}catch{}}
  bool closeTray,minTray,wasMax,red,leaving;Icon plain;
  void Tray(string pic,string tip,object[] items){
    if(tray==null){tray=new NotifyIcon{Icon=Icon};tray.MouseClick+=(s,e)=>{if(e.Button==MouseButtons.Left)Front();};}
    int cut=pic.IndexOf(',');if(pic!=trayPic&&cut>0){trayPic=pic;using(var b=new Bitmap(new MemoryStream(Convert.FromBase64String(pic.Substring(cut+1)))))using(var s=new Bitmap(b,SystemInformation.SmallIconSize)){var h=s.GetHicon();var old=trayIcon;trayIcon=(Icon)Icon.FromHandle(h).Clone();DestroyIcon(h);tray.Icon=trayIcon;if(red)Icon=trayIcon;else Icon=plain;if(old!=null)old.Dispose();}}
    tip="Rwnd"+(tip==""?"":": "+tip);tray.Text=tip.Length>63?tip.Substring(0,63):tip;var m=new ContextMenuStrip();
    for(int i=0;i<items.Length;i++){var d=(Dictionary<string,object>)items[i];if((bool)d["sep"]){m.Items.Add(new ToolStripSeparator());continue;}int n=i;m.Items.Add(new ToolStripMenuItem((string)d["label"],null,(s,e)=>Say("menu",n)){Enabled=(bool)d["on"],Checked=(bool)d["check"]});}
    m.Items.Add(new ToolStripSeparator());m.Items.Add(new ToolStripMenuItem("Exit",null,(s,e)=>{leaving=true;Close();}));var was=tray.ContextMenuStrip;tray.ContextMenuStrip=m;if(was!=null&&!was.Visible)was.Dispose();tray.Visible=true;}

  protected override async void OnFormClosing(FormClosingEventArgs e){
    base.OnFormClosing(e);if(closing==9||!ready||e.CloseReason==CloseReason.WindowsShutDown||e.CloseReason==CloseReason.TaskManagerClosing){End();return;}
    if(closeTray&&!leaving&&closing==0&&e.CloseReason==CloseReason.UserClosing&&tray!=null){e.Cancel=true;Remember();Hide();if(!told){told=true;Note.Show("Rwnd is still running","Find it by the clock. Right-click it there to exit.",true);}return;}
    e.Cancel=true;if(closing==2)return;
    if(closing==1){Front();if(MessageBox.Show(this,"Rwnd is still saving. If you close it now, you can recover the footage the next time you open it.\n\nClose without waiting?","Rwnd",MessageBoxButtons.YesNo,MessageBoxIcon.Warning,MessageBoxDefaultButton.Button2)==DialogResult.Yes){closing=9;Close();}return;}
    closing=2;string busy="";try{var t=web.CoreWebView2.ExecuteScriptAsync("window.__rwnd?window.__rwnd.busy():''");if(await Task.WhenAny(t,Task.Delay(2500))==t)busy=(t.Result??"").Trim('"');}catch{}
    if(busy!=""&&busy!="null"&&busy!="saving"){Front();if(MessageBox.Show(this,busy=="live"?"You are live. End the stream and close Rwnd? Anything you are recording is saved first.":"You are still recording. Stop, save it and close Rwnd?","Rwnd",MessageBoxButtons.YesNo,MessageBoxIcon.Question,MessageBoxDefaultButton.Button2)!=DialogResult.Yes){closing=0;leaving=false;return;}}
    closing=1;if(busy==""||busy=="null"){Remember();Hide();if(tray!=null)tray.Visible=false;}else Text="Rwnd: saving, then closing";
    Say("quit",null);if(busy==""||busy=="null"){await Task.Delay(20000);if(closing==1){closing=9;Close();}}}
  void Remember(){try{var r=WindowState==FormWindowState.Normal?Bounds:RestoreBounds;Directory.CreateDirectory(Program.Home);File.WriteAllText(place,r.X+" "+r.Y+" "+r.Width+" "+r.Height+" "+(WindowState==FormWindowState.Maximized?1:0));}catch{}}
  void End(){if(Visible)Remember();foreach(var i in hot.Keys)UnregisterHotKey(Handle,i);hot.Clear();if(tray!=null){tray.Visible=false;tray.Dispose();tray=null;}}
  bool told;
  protected override void OnResize(EventArgs e){base.OnResize(e);if(minTray&&tray!=null&&WindowState==FormWindowState.Minimized&&Visible)Hide();}
  protected override void WndProc(ref Message m){
    if(m.Msg==0x312){string k;if(hot.TryGetValue((int)m.WParam,out k))Say("key",k);}
    else if(m.Msg==Program.ShowMsg&&Program.ShowMsg!=0&&closing==0)Front();
    base.WndProc(ref m);}
  [DllImport("user32.dll")]static extern bool RegisterHotKey(IntPtr h,int id,uint m,uint k);[DllImport("user32.dll")]static extern bool UnregisterHotKey(IntPtr h,int id);
  [DllImport("user32.dll")]static extern bool SetForegroundWindow(IntPtr h);[DllImport("user32.dll")]static extern bool ShowWindow(IntPtr h,int c);[DllImport("user32.dll")]static extern bool DestroyIcon(IntPtr h);
  [DllImport("kernel32.dll")]static extern uint SetThreadExecutionState(uint f);
  [DllImport("dwmapi.dll")]static extern int DwmSetWindowAttribute(IntPtr h,int a,ref int v,int n);
}

// Windows' own folder picker, the one with the address bar and quick access
static class Pick{
  [ComImport,Guid("DC1C5A9C-E88A-4dde-A5A1-60F82A20AEF7")]class Dlg{}
  [ComImport,Guid("42f85136-db7e-439c-85f1-e4075d135fc8"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]interface IDlg{[PreserveSig]int Show(IntPtr h);void F1(uint c,IntPtr f);void F2(uint i);void F3(out uint i);void Adv(IntPtr e,out uint c);void Un(uint c);void SetOptions(uint o);void GetOptions(out uint o);void Def(IItem i);void SetFolder(IItem i);void GF(out IItem i);void GC(out IItem i);void SN([MarshalAs(UnmanagedType.LPWStr)]string n);void GN([MarshalAs(UnmanagedType.LPWStr)]out string n);void SetTitle([MarshalAs(UnmanagedType.LPWStr)]string t);void Ok([MarshalAs(UnmanagedType.LPWStr)]string t);void Lbl([MarshalAs(UnmanagedType.LPWStr)]string t);void GetResult(out IItem i);}
  [ComImport,Guid("43826D1E-E718-42EE-BC55-A1E261C37BFE"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]interface IItem{void B(IntPtr p,ref Guid a,ref Guid b,out IntPtr v);void P(out IItem i);void Name(uint n,[MarshalAs(UnmanagedType.LPWStr)]out string s);}
  [DllImport("shell32.dll",CharSet=CharSet.Unicode)]static extern int SHCreateItemFromParsingName(string p,IntPtr b,ref Guid g,out IItem i);
  public static string Folder(IntPtr h,string title,string start){try{var d=(IDlg)new Dlg();uint o;d.GetOptions(out o);d.SetOptions(o|0x20|0x40|0x800);d.SetTitle(title);var g=typeof(IItem).GUID;IItem i;
      if(!string.IsNullOrEmpty(start)&&Directory.Exists(start)&&SHCreateItemFromParsingName(start,IntPtr.Zero,ref g,out i)==0)d.SetFolder(i);if(d.Show(h)!=0)return "";d.GetResult(out i);string s;i.Name(0x80058000,out s);return s;}
    catch(Exception e){Program.Log(e);using(var f=new FolderBrowserDialog{Description=title,SelectedPath=start??"",ShowNewFolderButton=true})return f.ShowDialog()==DialogResult.OK?f.SelectedPath:"";}}}
// small alerts over the game. Windows leaves them out of screen capture, so they never end up in a recording.
class Note:Form{
  static Note now,dot;readonly string a,b;readonly bool isDot;readonly float k;readonly System.Windows.Forms.Timer t=new System.Windows.Forms.Timer();
  [DllImport("user32.dll")]static extern bool SetWindowDisplayAffinity(IntPtr h,uint a);[DllImport("user32.dll")]static extern bool SetWindowPos(IntPtr h,IntPtr z,int x,int y,int w,int hh,uint f);
  protected override CreateParams CreateParams{get{var c=base.CreateParams;c.ExStyle|=0x08000000|0x80|0x20|0x80000|8;return c;}}
  protected override bool ShowWithoutActivation{get{return true;}}
  Note(string a,string b,bool isDot){this.a=a;this.b=b;this.isDot=isDot;using(var g=Graphics.FromHwnd(IntPtr.Zero))k=g.DpiX/96f;FormBorderStyle=FormBorderStyle.None;ShowInTaskbar=false;StartPosition=FormStartPosition.Manual;DoubleBuffered=true;BackColor=Color.FromArgb(24,24,27);Opacity=isDot?.75:.96;
    var s=Screen.PrimaryScreen.Bounds;Size=isDot?new Size((int)(14*k),(int)(14*k)):new Size((int)(300*k),(int)((b==""?44:62)*k));Location=new Point(s.Right-Width-(int)((isDot?14:20)*k),s.Top+(int)((isDot?14:20)*k));
    var p=new System.Drawing.Drawing2D.GraphicsPath();if(isDot)p.AddEllipse(0,0,Width,Height);else{int r=(int)(20*k);p.AddArc(0,0,r,r,180,90);p.AddArc(Width-r,0,r,r,270,90);p.AddArc(Width-r,Height-r,r,r,0,90);p.AddArc(0,Height-r,r,r,90,90);p.CloseFigure();}Region=new Region(p);}
  protected override void OnPaint(PaintEventArgs e){var g=e.Graphics;g.SmoothingMode=System.Drawing.Drawing2D.SmoothingMode.AntiAlias;if(isDot){g.Clear(Color.FromArgb(255,70,70));return;}
    using(var c=new SolidBrush(Color.FromArgb(76,141,255)))g.FillEllipse(c,16*k,18*k,8*k,8*k);TextRenderer.DrawText(g,a,new Font("Segoe UI Semibold",9.75f),new Rectangle((int)(36*k),(int)((b==""?12:11)*k),Width-(int)(48*k),(int)(20*k)),Color.FromArgb(240,240,244),TextFormatFlags.EndEllipsis|TextFormatFlags.NoPrefix);
    if(b!="")TextRenderer.DrawText(g,b,new Font("Segoe UI",8.5f),new Rectangle((int)(36*k),(int)(33*k),Width-(int)(48*k),(int)(18*k)),Color.FromArgb(165,165,175),TextFormatFlags.EndEllipsis|TextFormatFlags.NoPrefix);}
  bool Up(bool must){var h=Handle;bool hid=false;try{hid=SetWindowDisplayAffinity(h,0x11);}catch{}if(!hid&&!must){Dispose();return false;}Show();SetWindowPos(h,(IntPtr)(-1),0,0,0,0,0x13);return true;}
  // must: show it even if this version of Windows would record it
  public static bool Show(string a,string b,bool must){if(now!=null){now.Close();now=null;}var n=new Note(a,b,false);if(!n.Up(must))return false;now=n;n.t.Interval=2600;n.t.Tick+=(s,e)=>{n.t.Stop();n.Close();if(now==n)now=null;};n.t.Start();return true;}
  public static void Dot(bool on){if(dot!=null){dot.Close();dot=null;}if(on){var n=new Note("","",true);if(n.Up(false))dot=n;}}
}
