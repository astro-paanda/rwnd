using System;using System.IO;using System.Net.WebSockets;using System.Security.Cryptography;using System.Text;using System.Text.RegularExpressions;using System.Threading;
public static class RwObs{static ClientWebSocket ws;static StreamWriter o;static object gate=new object();
static void Say(string s){lock(o){o.WriteLine(s);o.Flush();}}
static void Send(string s){byte[] b=Encoding.UTF8.GetBytes(s);lock(gate)ws.SendAsync(new ArraySegment<byte>(b),WebSocketMessageType.Text,true,CancellationToken.None).Wait();}
static string Read(){MemoryStream m=new MemoryStream();byte[] b=new byte[1<<17];while(true){WebSocketReceiveResult r=ws.ReceiveAsync(new ArraySegment<byte>(b),CancellationToken.None).Result;if(r.MessageType==WebSocketMessageType.Close)throw new Exception("closed "+(int)(r.CloseStatus??0));m.Write(b,0,r.Count);if(r.EndOfMessage)return Encoding.UTF8.GetString(m.GetBuffer(),0,(int)m.Length).Replace("\r","").Replace("\n","");}}
static string H(string s){using(SHA256 h=SHA256.Create())return Convert.ToBase64String(h.ComputeHash(Encoding.UTF8.GetBytes(s)));}
static string F(string s,string k){Match m=Regex.Match(s,"\""+k+"\":\\s*\"([^\"]*)\"");return m.Success?m.Groups[1].Value:"";}
public static void Go(){o=new StreamWriter(Console.OpenStandardOutput(),new UTF8Encoding(false));int port=int.Parse(Console.In.ReadLine());string pw=Console.In.ReadLine();int secs=int.Parse(Console.In.ReadLine());DateTime end=DateTime.Now.AddSeconds(secs);
while(true){try{ws=new ClientWebSocket();ws.Options.Proxy=null;ws.ConnectAsync(new Uri("ws://127.0.0.1:"+port),CancellationToken.None).Wait(4000);if(ws.State!=WebSocketState.Open)throw new Exception("not open");break;}catch(Exception){if(DateTime.Now>end){Say("FAIL no answer");return;}Thread.Sleep(400);}}
string hello=Read(),auth="",ch=F(hello,"challenge");if(ch!="")auth=",\"authentication\":\""+H(H(pw+F(hello,"salt"))+ch)+"\"";Send("{\"op\":1,\"d\":{\"rpcVersion\":1,\"eventSubscriptions\":65601"+auth+"}}");
try{Read();}catch(Exception){Say("FAIL password");return;}
Thread t=new Thread(delegate(){string s;while((s=Console.In.ReadLine())!=null)if(s!="")try{Send(s);}catch(Exception){return;}});t.IsBackground=true;t.Start();Say("READY 0");int n=0;
try{while(true){string s=Read();if(s.IndexOf("\"InputVolumeMeters\"",StringComparison.Ordinal)>0&&(++n%2)!=0)continue;Say("M "+s);}}catch(Exception){Say("FAIL gone");}}}
