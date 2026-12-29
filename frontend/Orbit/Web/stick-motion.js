// Take a snapshot only on a view change. Keep the live SVG (and all hit
// targets) in place under a non-interactive canvas until the particles settle.
function stickMotion(plot,{underlay=null,clipWidth=null,durationMs=null,isolate=null}={}){
  const screen=plot.parentNode,layer=document.createElement('canvas')
  // The IMU frame is mounted before its rack gets its final grid height.
  // Its two drawing layers already share the same logical coordinate system.
  layer.width=underlay?.width??screen.clientWidth
  layer.height=underlay?.height??screen.clientHeight
  layer.className='stickMotion'
  layer.setAttribute('aria-hidden','true')
  layer.hidden=true
  screen.append(layer)
  const ctx=layer.getContext('2d')
  const reduce=matchMedia('(prefers-reduced-motion: reduce)')
  let generation=0,frame,pending
  const buffer=()=>layer.cloneNode(false)
  function snapshot(partial){
    const copy=plot.cloneNode(true)
    const width=plot.clientWidth,height=plot.clientHeight
    copy.setAttribute('width',width)
    copy.setAttribute('height',height)
    if(!underlay)copy.setAttribute('shape-rendering','crispEdges')
    // Resolve the host theme before decoding as an isolated SVG image.
    const nodes=plot.querySelectorAll('*')
    copy.querySelectorAll('*').forEach((node,i)=>{
      const css=getComputedStyle(nodes[i])
      for(const key of ['display','opacity','fill','fill-opacity','stroke','stroke-width',
        'stroke-opacity','stroke-dasharray','stroke-linecap','stroke-linejoin','clip-path'])
        node.style.setProperty(key,css.getPropertyValue(key))
      if(node.matches('text')){
        node.style.font=css.font
        node.style.textAnchor=css.textAnchor
      }
      if(node.matches('.scopeGrip'))node.style.transform=css.transform
    })
    if(isolate)isolate(copy,partial)
    else if(partial){
      for(const node of copy.children)if(!node.matches('.stickArt,defs,.stickGrid'))node.remove()
      copy.querySelector('.stickGrid').querySelectorAll(':scope > :not(defs)').forEach(n=>n.remove())
      copy.querySelectorAll('.stickHandle').forEach(n=>n.remove())
    }
    const canvas=buffer()
    const target=canvas.getContext('2d')
    if(underlay&&!underlay.hidden)target.drawImage(underlay,0,0,width,height)
    const image=new Image()
    image.src='data:image/svg+xml;charset=utf-8,'+encodeURIComponent(new XMLSerializer().serializeToString(copy))
    return image.decode().then(()=>{
      target.drawImage(image,(layer.width-width)/2,(layer.height-height)/2)
      if(clipWidth)target.clearRect(clipWidth,0,layer.width,layer.height)
      return canvas
    })
  }
  function cancel(){
    generation++
    cancelAnimationFrame(frame)
    layer.hidden=true
    delete plot.dataset.motion
    plot.dataset.transition='ready'
    pending=null
  }
  function stop(){
    const commit=pending
    cancel()
    // Direct manipulation needs the latest projection even if decoding is pending.
    commit?.()
  }
  function change(update,partial=false){
    if(reduce.matches||!layer.width||!layer.height){stop();update();return}
    // If a second stage is chosen mid-flight, release the visible particles.
    let before
    const mode=partial?'shape':'stage'
    if(!layer.hidden&&plot.dataset.motion===mode){
      before=buffer()
      before.getContext('2d').drawImage(layer,0,0)
    }else{
      delete plot.dataset.motion
      before=snapshot(partial)
    }
    cancel()
    const run=generation
    function captureTarget(old){
      if(run!==generation)return
      pending=null
      update()
      const after=snapshot(partial)
      plot.dataset.motion=mode
      if(old instanceof HTMLCanvasElement){
        ctx.clearRect(0,0,layer.width,layer.height)
        ctx.drawImage(old,0,0)
        layer.hidden=false
      }
      return Promise.all([old,after])
    }
    // Keep the current axes visible while their SVG decodes. Hand off to the
    // captured frame in the same turn as the new projection is painted.
    const waitForSource=underlay&&!(before instanceof HTMLCanvasElement)
    if(waitForSource)pending=update
    const pair=waitForSource?before.then(captureTarget):captureTarget(before)
    pair.then(images=>{
      if(run!==generation)return
      const [old,next]=images
      // The 20% region wash must not turn into a solid cloud of bright dots.
      // Keep even the faint 22% polar grid when the whole stage changes.
      const minAlpha=54
      const t={old,minAlpha,from:sample6(old,minAlpha)},start=performance.now()
      const duration=durationMs??(partial?scopeMotion.shape:scopeMotion.stage)
      function animate(now){
        const age=Math.max(0,now-start)
        if(age>=duration||reduce.matches){stop();return}
        paintMorph6(ctx,next,layer.width,layer.height,t,age*scopeMotion.stage/duration,true)
        plot.dataset.transition=next.dataset.transition
        layer.hidden=false
        frame=requestAnimationFrame(animate)
      }
      animate(start)
    }).catch(err=>{
      if(run===generation)stop()
      console.warn('Stick transition skipped',err)
    })
  }
  return {change,stop}
}
