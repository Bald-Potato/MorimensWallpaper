// Installed at document creation only for an imported wallpaper.
(() => {
  if (window.top !== window) return;
  const request=window.requestAnimationFrame.bind(window);
  const cancel=window.cancelAnimationFrame.bind(window);
  const pending=new Map();
  let serial=0, frame=0, paused=false, next=0, fps=30;
  function tick(now) {
    frame=0;
    if(paused)return;
    if(now+.7>=next) {
      next=now+1000/fps;
      for(const id of [...pending.keys()]) {
        const callback=pending.get(id);
        pending.delete(id);
        try{callback?.(now)}catch(e){console.error(e)}
      }
    }
    schedule();
  }
  function schedule(){
    if(!paused&&!frame&&pending.size)frame=request(tick);
  }
  window.requestAnimationFrame=callback=>{
    pending.set(++serial,callback);schedule();return serial;
  };
  window.cancelAnimationFrame=id=>pending.delete(id);
  const frozen=new Set();
  window.morimensConfigure=(stop,rate,brightness)=>{
    fps=rate;
    if(document.body){
      let shade=document.getElementById('morimens-dimmer');
      if(!shade){
        shade=document.createElement('div');
        shade.id='morimens-dimmer';
        shade.style.cssText='position:fixed;inset:0;pointer-events:none;z-index:2147483647;background:black';
        document.body.append(shade);
      }
      shade.style.opacity=String(1-brightness/100);
    }
    if(stop===paused)return;
    paused=stop;
    if(paused){
      cancel(frame);frame=0;
      for(const a of document.getAnimations()){
        if(a.playState==='running'){a.pause();frozen.add(a)}
      }
      for(const a of document.querySelectorAll('video,audio')){
        if(!a.paused){a.pause();frozen.add(a)}
      }
    }else{
      for(const a of frozen){try{a.play()?.catch(()=>{})}catch{}}
      frozen.clear();next=0;schedule();
    }
  };
})();
