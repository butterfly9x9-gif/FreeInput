function paintStops(ctx){
  const r=rigState(),stage=r.stages[r.selected]
  const w=ctx.canvas.clientWidth,h=ctx.canvas.clientHeight
  for(const p of handles6){
    if(p.kind!=='shape')continue
    const hot=activeAxis41===p.axis
    const x=Math.round(p.x),y=Math.round(p.y)
    ctx.save()
    if(Math.hypot(p.x-p.origin[0],p.y-p.origin[1])>=12){
      ctx.fillStyle='#1d1c29'
      ctx.fillRect(x-9,y-9,18,18)
      ctx.fillStyle=hot?scopeInk.after:'#fffdf7'
      ctx.fillRect(x-7,y-7,14,14)
      ctx.fillStyle='#1d1c29'
      ctx.fillRect(x-4,y-4,8,8)
      if(hot){ctx.fillStyle=scopeInk.after;ctx.fillRect(x-2,y-2,4,4)}
    }
    if(document.body.classList.contains("pixelParts")&&Math.hypot(p.x-p.origin[0],p.y-p.origin[1])>=12)pixelPoint(ctx,x,y)
    if(hot){
      const n=stage[p.key]
      const label=(p.uniform?'':'XYZ'[p.axis]+'  ')+Number(n.toFixed(3))+' °/s'
      ctx.font='bold 15px Consolas, monospace'
      const width=Math.ceil(ctx.measureText(label).width)+18
      const left=Math.max(6,Math.min(w-width-6,x+width+15>w?x-width-14:x+14))
      const top=Math.min(h-31,Math.max(4,y-37))
      ctx.fillStyle=scopeInk.after;ctx.fillRect(left,top,width,28)
      ctx.fillStyle='#191820';ctx.fillText(label,left+9,top+19)
    }
    ctx.restore()
  }
}

// Capture only the two threshold surfaces. Sensor traces, projected axes and
// handles stay on the main canvas and never enter the particle sampler.
let lastVolume, volumeMotion
function resetVolumeMotion(){
  lastVolume=volumeMotion=null
}
function drawThresholdVolume(ctx,project,w,h,r,m,dead,end,scale,now,dynamic){
  if(w<=0||h<=0)return
  const three=r.selected==='space', reduction=r.focus==='reduction'
  const page=r.selected+'/'+r.focus
  const camera=[w,h,...r.camera,scale].join('/')
  const geometry=[m.shape,...dead,...(reduction?end:[])].join('/')
  const next={page,camera,size:w+"/"+h,geometry,shape:m.shape,dead,end,scale}
  function paint(target,v){
    wireVolume(target,project,v.dead.map(n=>n/v.scale),'#ecebe6',three,v.shape,reduction?.18:1)
    if(reduction)wireVolume(target,project,v.end.map(n=>n/v.scale),'#ff719a',three,v.shape,.9)
  }
  function layer(v){
    const canvas=document.createElement('canvas')
    canvas.width=w
    canvas.height=h
    paint(canvas.getContext('2d'),v)
    return canvas
  }
  const previous=lastVolume
  lastVolume=next
  if(!dynamic||previous?.page!==page)volumeMotion=null
  else if(previous.shape!==next.shape || (volumeMotion && previous.size!==next.size)){
    // The host briefly measures the unslotted canvas while rebuilding the rack.
    // Reproject both surfaces after it settles, without moving the viewer.
    const from=previous.shape!==next.shape?previous:volumeMotion.fromShape
    // A fast second selection replaces the pending transition immediately.
    transition6=null
    const old=layer(from)
    volumeMotion={start:now,fromShape:from,old,from:sample6(old),surface:layer(next),to:null}
  }else if(previous.camera!==camera||previous.geometry!==geometry||drag41){
    volumeMotion=null
  }
  if(volumeMotion){
    const age=(now-volumeMotion.start)/scopeMotion.shape
    if(age<1){
      paintMorph6(ctx,volumeMotion.surface,w,h,volumeMotion,age*scopeMotion.stage,false)
      return
    }
    volumeMotion=null
  }
  paint(ctx,next)
}
