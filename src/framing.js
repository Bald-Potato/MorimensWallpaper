// Centers are measured in the target viewport, not the monitor's desktop coordinates.
(() => {
  if (window.morimensFrame) return;
  let zoom = 1, offsetX = 0, offsetY = 0, original = false, observed;
  const observer = new ResizeObserver(place);
  let saved;
  const properties = ['transform-origin', 'scale', 'translate', 'overflow-x', 'overflow-y'];
  function place() {
    const canvas = original ? document.querySelector('canvas') : null;
    const root = canvas || document.documentElement;
    if (canvas && observed !== canvas) {
      observer.disconnect();
      observer.observe(canvas);
      observed = canvas;
    }
    const cw = canvas ? parseFloat(canvas.style.width) || canvas.clientWidth : innerWidth;
    const ch = canvas ? parseFloat(canvas.style.height) || canvas.clientHeight : innerHeight;
    const tx = Math.abs(cw * zoom - innerWidth) * offsetX / 2;
    const ty = Math.abs(ch * zoom - innerHeight) * offsetY / 2;
    if (canvas) {
      canvas.style.transformOrigin = 'center';
      canvas.style.transform = 'translate(-50%,-50%) translate('+tx+'px,'+ty+'px) scale('+zoom+')';
    } else {
      // For a self-contained custom page scale its entire layout as one viewport.
      const style = root.style;
      if (zoom === 1) {
        if (saved) for (const prop of saved) style.setProperty(...prop);
        saved = null;
        return;
      }
      saved ??= properties.map(p => [p, style.getPropertyValue(p), style.getPropertyPriority(p)]);
      style.transformOrigin = '50vw 50vh';
      style.scale = String(zoom);
      style.translate = tx+'px '+ty+'px';
      style.overflow = 'clip';
    }
  }
  window.morimensFrame = (z, x, y, preset) => {
    zoom = z/100;
    offsetX = x/10000;
    offsetY = y/10000;
    original = preset;
    place();
  };
  window.addEventListener('resize', place);
})();
