// The gyro canvas and the SVG instruments use the same two-unit raster.
// Only paint is snapped. The parameter model and pointer transforms stay continuous.
const scopeArt = (()=>{
  function raster(points,plot,grid=2){
    let prevX,prevY
    for(let i=1;i<points.length;i++){
      const [x0,y0]=points[i-1],[x,y]=points[i]
      const length=Math.max(Math.abs(x-x0),Math.abs(y-y0))
      const steps=Math.min(2048,Math.max(1,Math.ceil(length/grid)))
      for(let j=0;j<=steps;j++){
        const a=grid*Math.round((x0+(x-x0)*j/steps)/grid)
        const b=grid*Math.round((y0+(y-y0)*j/steps)/grid)
        if(prevX!==a||prevY!==b)plot(a,b)
        prevX=a;prevY=b
      }
    }
  }
  function trace(points,cls='response',grid=2){
    let d=''
    raster(points,(x,y)=>{d+='M'+x+' '+y+'h2v2h-2Z'},grid)
    return '<path pointer-events="none" class="scopePixels '+cls+'" transform="translate(-1 -1)" d="'+d+'"/>'
  }
  function ring(x,y,rx,ry,cls,start=0,span=360){
    const n=Math.max(8,Math.ceil(Math.max(rx,ry)*span*Math.PI/360))
    return trace(Array.from({length:n+1},(_,i)=>{
      const t=(start+span*i/n)*Math.PI/180
      return [x+rx*Math.sin(t),y-ry*Math.cos(t)]
    }),cls)
  }
  // The model provides either a sampled polyline or a pair of elliptical arcs.
  // Preserve the exact SVG path for clipping and for pointer hit testing.
  function edge(d){
    if(!d.includes('A')){
      return trace(d.slice(1).split('L').map(s=>s.trim().split(/[ ,]+/).map(Number)))
    }
    const arc=document.createElementNS('http://www.w3.org/2000/svg','path')
    arc.setAttribute('d',d)
    const length=arc.getTotalLength()
    if(!length)return ''
    const n=Math.ceil(length/2)
    return trace(Array.from({length:n+1},(_,i)=>{
      const p=arc.getPointAtLength(length*i/n)
      return [p.x,p.y]
    }))
  }
  function layers(put){
    for(const [tone,s] of [['ink',11],['face',9],['signal',6]]){
      put(tone,-s,3-s,2*s,2*s-6)
      put(tone,3-s,-s,2*s-6,2*s)
    }
    put('face',-3,-3,4,3)
  }
  const colors={ink:'#191820',face:'#fffdf7',signal:'#ff719a'}
  function point(ctx,x,y){
    x=Math.round(x);y=Math.round(y)
    ctx.save()
    layers((tone,u,v,w,h)=>{
      ctx.fillStyle=colors[tone]
      ctx.fillRect(x+u,y+v,w,h)
    })
    ctx.restore()
  }
  const paths={}
  layers((tone,x,y,w,h)=>{
    paths[tone]=(paths[tone]||'')+'M'+x+' '+y+'h'+w+'v'+h+'h-'+w+'Z'
  })
  function grip(active=true){
    return '<g class="scopeGrip" pointer-events="none" stroke="none">'+
      '<path fill="var(--ink)" d="'+paths.ink+'"/><path fill="var(--face)" d="'+paths.face+'"/>'+
      '<path fill="var(--'+(active?'signal':'fi-display')+')" d="'+paths.signal+'"/>'+
      (active?'<path fill="var(--face)" d="M-3-3h4v3h-4z"/>':'')+'</g>'
  }
  return {point,grip,raster,trace,ring,edge}
})()
