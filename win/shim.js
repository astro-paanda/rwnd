(()=>{ if(window.top!==window||location.origin!=='https://rwnd.local')return;
const w=window.chrome.webview,wait=new Map(),procs=new Map(),keys=new Map();let n=0,menu={};
const call=(op,...a)=>new Promise((ok,no)=>{const id=++n;wait.set(id,[ok,no]);w.postMessage(JSON.stringify({id,op,a}))});
w.addEventListener('message',e=>{const m=e.data;
  if(m.k==='r'){const p=wait.get(m.id);wait.delete(m.id);if(p)'e' in m?p[1](new Error(m.e)):p[0](m.v)}
  else if(m.k==='p'){const l=procs.get(m.id);if(!l)return;for(const f of l[m.ev]||[])try{f(m.ev==='error'?new Error(m.d):m.d,null)}catch(x){setTimeout(()=>{throw x})}
    if(m.ev==='close'||m.ev==='error')procs.delete(m.id)}
  else if(m.k==='key')keys.get(m.d)?.();
  else if(m.k==='upd')D.onUpd?.(m.d);
  else if(m.k==='drop')D.onDrop?.(m.d);
  else if(m.k==='menu')menu[m.d]?.();
  else if(m.k==='quit')(async()=>{try{await window.__rwnd?.quit()}catch{}call('app.bye')})();
});
const b64=u=>{let s='';for(let i=0;i<u.length;i+=32768)s+=String.fromCharCode(...u.subarray(i,i+32768));return btoa(s)};
const data=(d,enc)=>typeof d==='string'?[d,enc||'utf8']:[b64(d),'base64'];
const fs={readFile:async(p,enc)=>{const r=await call('fs.read',p,enc||'base64');return enc?r:Uint8Array.from(atob(r),c=>c.charCodeAt(0))},
  writeFile:(p,d,enc)=>call('fs.write',p,...data(d,enc)),appendFile:(p,d,enc)=>call('fs.append',p,...data(d,enc)),
  readdir:p=>call('fs.readdir',p),stat:p=>call('fs.stat',p),lstat:p=>call('fs.stat',p),exists:p=>call('fs.exists',p),mkdir:(p,o)=>call('fs.mkdir',p),
  rm:(p,o)=>call('fs.rm',p,!!o?.recursive,!!o?.force),rmdir:p=>call('fs.rm',p,false,false),rename:(a,b)=>call('fs.rename',a,b),copyFile:(a,b)=>call('fs.copy',a,b)};
const childProcess={exec:(c,o={})=>call('exec',c,o.input??null,o.timeout||0,o.cwd||null),
  spawn(cmd,args=[],o={}){const id=++n,l={};procs.set(id,l);const on=k=>({on:(_,f)=>{(l[k]??=[]).push(f)}});
    const pid=call('spawn',id,cmd,args.map(String),o.cwd||null);pid.catch(()=>{});
    return{pid:pid.catch(()=>null),stdout:on('out'),stderr:on('err'),stdin:{write:s=>call('stdin',id,String(s)),end:()=>call('stdin',id,null)},on:(e,f)=>{(l[e==='exit'?'close':e]??=[]).push(f)},kill:()=>call('kill',id)}}};
const D={install:{state:async()=>'installed'},permissions:{state:async()=>'granted',request:async()=>({}),manage:async()=>{}},
  app:{dock:{setIcon:async()=>({written:true})}},os:{platform:async()=>'win32',info:()=>call('os.info')},
  window:{show:()=>call('win.show')},shell:{openPath:p=>call('sh.open',p),showItemInFolder:p=>call('sh.show',p),trashItem:p=>call('sh.trash',p)},
  tray:{set(o){menu={};const items=(o.menu||[]).map((m,i)=>{if(m.click)menu[i]=()=>m.click(m);return{label:m.label||'',sep:m.type==='separator',on:m.enabled!==false,check:!!m.checked}});return call('tray',o.icon||'',o.toolTip||'',items)}},
  globalShortcut:{register:async(k,f)=>{const ok=await call('key.on',k);if(ok)keys.set(k,f);return ok},unregisterAll:()=>{keys.clear();return call('key.off')}},
  // things only the Windows program has; the page checks for each before it uses it
  preview:{port:()=>call('pre.port'),next:n=>call('pre.next',n)},screens:()=>call('sys.screens'),mic:()=>call('sys.mic'),
  pick:{folder:(t,p)=>call('dlg.folder',t,p||''),open:(t,f,p)=>call('dlg.open',t,f,p||''),save:(t,f,p)=>call('dlg.save',t,f,p||'')},
  upd:{find:()=>call('upd.find'),get:()=>call('upd.get'),file:p=>call('upd.file',p),swap:()=>call('upd.swap'),done:()=>call('upd.done')},onUpd:null,
  app2:{ver:'@SHORT@',opts:o=>call('win.opts',o),awake:b=>call('win.awake',b),toast:(a,b,m)=>call('win.toast',a,b||'',!!m),dot:b=>call('win.dot',b),red:b=>call('win.red',b),full:b=>call('win.full',b),copyFiles:l=>call('win.copyFiles',l),copyText:t=>call('win.copyText',t)},
  onDrop:null,fs,childProcess};
addEventListener('dragover',e=>{if(e.dataTransfer?.types.includes('Files')){e.preventDefault();document.documentElement.classList.add('dropping')}});addEventListener('dragleave',e=>{if(!e.relatedTarget)document.documentElement.classList.remove('dropping')});
addEventListener('drop',e=>{document.documentElement.classList.remove('dropping');const f=[...e.dataTransfer?.files||[]];if(f.length){e.preventDefault();w.postMessageWithAdditionalObjects('drop',f)}});
window.claude={use:async k=>k==='desktop'?D:null};
addEventListener('DOMContentLoaded',()=>{let was;const look=()=>{const c=getComputedStyle(document.body).backgroundColor.match(/[\d.]+/g)||[0,0,0],s=c.slice(0,3).join();if(s!==was){was=s;call('win.tone',...c.slice(0,3).map(Number)).catch(()=>{})}};look();new MutationObserver(()=>setTimeout(look,300)).observe(document.documentElement,{attributes:true});new MutationObserver(()=>setTimeout(look,300)).observe(document.body,{attributes:true})});
})();
