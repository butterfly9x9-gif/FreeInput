// Hit testing uses the same projected polylines as the scope, including
// zoom, inverse curves and the flat sections at either end.
const accelPicks = new WeakMap()
const accelDash = {X:[10,5],Y:[4,4],Z:[10,4,2,4]}

function mountAccelLegend(plot,canvas,stage,m,disabled) {
  const legend=document.createElement('div')
  legend.className='accel-legend'
  legend.role='group'
  legend.setAttribute('aria-label','选择加速曲线')
  plot.append(legend)
  const picker={paths:new Map(),hot:null}
  accelPicks.set(canvas,picker)
  function highlight(id){
    if(picker.hot===id)return
    picker.hot=id
    for(const item of legend.children)item.toggleAttribute('data-hot',item.dataset.curveAxis===id)
  }
  for(const {id,selected} of gyroAccel.curves(stage,m)){
    const item=document.createElement('button')
    item.type='button'
    item.dataset.curveAxis=id
    item.disabled=disabled
    item.setAttribute('aria-label',id+' 轴')
    item.setAttribute('aria-pressed',String(selected))
    const glyph=document.createElement('canvas')
    glyph.width=50;glyph.height=20
    const ctx=glyph.getContext('2d')
    const ink=selected?scopeInk.after:'#edeaf2'
    paintLine(ctx,[[0,10],[29,10]],ink,selected?3:2,selected?[]:accelDash[id])
    ctx.fillStyle=ink
    axisGlyph(ctx,'XYZ'.indexOf(id),43,10)
    item.append(glyph)
    item.onpointerenter=item.onfocus=()=>highlight(id)
    item.onpointerleave=item.onblur=()=>highlight(null)
    item.onclick=()=>gyroAccel.select(stage,id)
    legend.append(item)
  }
  if(disabled)return
  function hit(e) {
    if(!m.accel||!picker.plot)return null
    const [x,y]=rigCanvasPoint(canvas,e),box=picker.plot
    if(x<box.x-4||x>box.x+box.w+4||y<box.y-4||y>box.y+box.h+4)return null
    if(handles6.some(h=>Math.hypot(x-h.x,y-h.y)<22))return null
    let best=8, winner=null
    for(const [id,points] of picker.paths){
      for(let i=1;i<points.length;i++){
        const [x0,y0]=points[i-1],[x1,y1]=points[i]
        if(x<x0-best||x>x1+best)continue
        const dx=x1-x0,dy=y1-y0
        const t=Math.max(0,Math.min(1,((x-x0)*dx+(y-y0)*dy)/(dx*dx+dy*dy||1)))
        const d=Math.hypot(x-x0-t*dx,y-y0-t*dy)
        if(d<best || (id===m.accelAxis && d<=best+1)){best=d;winner=id}
      }
    }
    return winner===m.accelAxis?null:winner
  }
  let pressed
  plot.addEventListener('pointermove',e=>{
    if(e.composedPath()[0]!==canvas||e.buttons)return
    const id=hit(e)
    canvas.style.cursor=id?'pointer':'crosshair'
    highlight(id)
  })
  plot.addEventListener('pointerleave',()=>{highlight(null);pressed=null})
  plot.addEventListener('pointerdown',e=>{
    pressed=null
    if(e.button!==0||e.composedPath()[0]!==canvas)return
    const id=hit(e)
    if(id)pressed={id,x:e.clientX,y:e.clientY}
  })
  plot.addEventListener('pointercancel',()=>{pressed=null})
  plot.addEventListener('click',e=>{
    const start=pressed
    pressed=null
    if(start&&e.composedPath()[0]===canvas&&Math.hypot(e.clientX-start.x,e.clientY-start.y)<6
        &&hit(e)===start.id)gyroAccel.select(stage,start.id)
  })
}

// All axes share one viewport. Comparison strokes have no interactive handles.
function drawAccelerationPlot(ctx,w,h,r,m,editable) {
  const curves=gyroAccel.curves(r.selected,m)
  const max=curveScale6?.max || Math.max(240,...curves.map(c=>c.m.accelMax*1.15))/viewZoom41()
  const top=curveScale6?.top || Math.max(2,...curves.map(c=>Math.ceil(c.m.gain)))
  const plot={x:54,y:42,w:Math.max(40,w-82),h:h-90}
  const px=v=>plot.x+v/max*plot.w
  const py=v=>plot.y+plot.h-(v-1)/(top-1)*plot.h
  const right=plot.x+plot.w
  const color=c=>!m.accel?'#999995':c.selected?scopeInk.after:'#dedde5'
  const dash=c=>c.selected?[]:accelDash[c.id]

  ctx.save()
  ctx.clearRect(0,0,w,h)
  ctx.font='10px Consolas'
  for(let i=0;i<=4;i++){
    const x=plot.x+i*plot.w/4,y=plot.y+i*plot.h/4
    paintLine(ctx,[[plot.x,y],[right,y]],'#ffffff26')
    paintLine(ctx,[[x,plot.y],[x,plot.y+plot.h]],'#ffffff26')
    ctx.fillStyle='#e0ded6'
    ctx.fillText((1+(top-1)*(1-i/4)).toFixed(1)+'×',5,y+4)
    ctx.fillText(Math.round(i*max/4),x-8,plot.y+plot.h+18)
  }
  ctx.fillStyle='#fffdf7'
  const caption=curves.length===1?'合成角速度':m.accelAxis+' 轴角速度'
  ctx.fillText(m.accel?caption+' → 加速倍率':'BYPASS / 加速关闭 · 开启后可调',12,18)
  ctx.fillText('°/s',w-32,h-13)
  const picker=accelPicks.get(ctx.canvas)
  if(picker)picker.plot=plot
  const handles=[]
  ctx.beginPath()
  ctx.rect(plot.x-2,plot.y-2,plot.w+4,plot.h+4)
  ctx.clip()
  function draw(c) {
    const a=c.m, start=a.startGain22??1
    const x=p=>px(a.accelMin+p.x*(a.accelMax-a.accelMin))
    const y=p=>py(start+p.y*(a.gain-start))
    const points=[[plot.x,py(start)],[px(a.accelMin),py(start)]]
    for(const {a:p,b,c:l,d} of responseCurve.segments(a.nodes13||[],a.smooth,a.inverseCurve)){
      if(l){
        // Sample by Bezier parameter, including near-vertical inverse tangents.
        const steps=Math.min(256,Math.ceil(Math.hypot(x(b)-x(p),y(b)-y(p))/3))
        for(let i=1;i<steps;i++){
          const t=i/steps
          points.push([responseCurve.cubic(x(p),x(l),x(d),x(b),t),
                       responseCurve.cubic(y(p),y(l),y(d),y(b),t)])
        }
      }
      points.push([x(b),y(b)])
    }
    if(px(a.accelMax)<right)points.push([right,py(a.gain)])
    picker?.paths.set(c.id,points)
    ctx.globalAlpha=c.selected ? 1 : picker?.hot===c.id ? .94 : .52
    paintLine(ctx,points,color(c),c.selected?2.5:1.8,dash(c))
    if(!c.selected||!editable||!m.accel)return
    function handle(id,x,y,index){
      if(x<=right && y>=plot.y-1)handles.push({kind:'curve',id,index,x,y,plot,max,top})
    }
    handle('start',px(a.accelMin),py(start))
    handle('end',px(a.accelMax),py(a.gain))
    a.nodes13.forEach((p,i)=>handle('node',x(p),y(p),i))
  }
  for(const c of curves)if(!c.selected)draw(c)
  draw(curves.find(c=>c.selected))
  ctx.restore()
  return handles
}
