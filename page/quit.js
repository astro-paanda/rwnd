// closing the window: stop and save whatever is running, then let the app go
const saving_=()=>clips.some(c=>c.state&&!/^Not /.test(c.state));
window.__rwnd={busy:()=>live?'live':rec?'rec':saving_()?'saving':'',quit:async()=>{
  const was=!!(rec||live||saving_());replay=false;previewOn=false;if(was)notice('Saving, then closing.');
  if(live)await endLive();if(rec)await toggleRec();while(working||O.busy)await wait(60);if(E&&!E.obs)await halt();while(saving_()||(E&&!E.obs))await wait(100);
  if(O.pid)await obsQuit();await wait(was?1000:200)}};
