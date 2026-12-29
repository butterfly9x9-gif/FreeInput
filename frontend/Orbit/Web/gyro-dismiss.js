// Only the backdrop dismisses. Panels include their labels, padding and gaps.
// A drag released outside its original handle must not dismiss the instrument.
function dismissOnBlank(root, close) {
  let start
  // The instrument lives in an iframe and an open shadow root. Use the actual
  // surfaces on the composed path, not their full-window positioning hosts.
  const inside = [
    '.studioDialog','.buttonRig','.gyroTitle','.gyroActions','.inputBadge','#strip',
    '.rack','.scope','.chain','#rig-inspector',
    'button','input','select','textarea','label','a[href]','[contenteditable=true]',
    '[role=button]','[role=slider]','[role=switch]','summary','#vector-scope',
    '.keyWave','.samplePress','.range49','.wheel49','.direction49','.bend-row49','.hardware-toggle',
    '.knob-unit','.rotary-face27','.mode-face52'
  ].join(',')
  const blank = event => !event.composedPath().some(el=>el.matches?.(inside))
  const down = event => {
    start = event.isPrimary && event.button === 0 && blank(event)
      ? [event.clientX,event.clientY] : null
  }
  const click = event => {
    const from = start
    start = null
    if (from && event.detail && event.button === 0 && blank(event)
        && Math.hypot(event.clientX-from[0],event.clientY-from[1]) < 6) close()
  }
  const cancel = () => {start = null}
  root.addEventListener('pointercancel',cancel,true)
  root.addEventListener('pointerdown',down,true)
  root.addEventListener('click',click,true)
  return () => {
    root.removeEventListener('pointercancel',cancel,true)
    root.removeEventListener('pointerdown',down,true)
    root.removeEventListener('click',click,true)
  }
}