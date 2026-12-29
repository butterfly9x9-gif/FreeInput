function createMotionArt(paintLine,background){
// Project the reference ellipsoid into the same orthographic camera as the input.
// Its silhouette is constructed from the projected basis, so it stays round during orbit.
function drawShell(ctx,project,radii,color,opacity){
  const o=project([0,0,0])
  const axes=radii.map((v,i)=>{
    const a=[0,0,0];a[i]=v
    return project(a).map((n,j)=>n-o[j])
  })
  const rx=Math.hypot(...axes.map(a=>a[0]))
  const skew=axes.reduce((n,a)=>n+a[0]*a[1],0)/(rx||1)
  const ry=Math.sqrt(Math.max(0,axes.reduce((n,a)=>n+a[1]**2,0)-skew*skew))
  const circle=callback=>Array.from({length:121},(_,i)=>callback(Math.cos(i*Math.PI/60),Math.sin(i*Math.PI/60)))
  const rim=circle((c,s)=>[o[0]+c*rx,o[1]+c*skew+s*ry])
  ctx.save()
  ctx.globalAlpha=opacity
  paintLine(ctx,rim,color,1.9)
  ctx.fillStyle='#fffdf712';ctx.fill()
  for(let i=0;i<3;i++){
    const a=axes[i],b=axes[(i+1)%3]
    const loop=circle((c,s)=>[o[0]+a[0]*c+b[0]*s,o[1]+a[1]*c+b[1]*s])
    paintLine(ctx,loop,color,1.25,[4,4])
  }
  ctx.restore()
}
const axisGlyphs=[[17,17,10,4,10,17,17],[17,17,10,4,4,4,4],[31,1,2,4,8,16,31]]
function axisGlyph(ctx,i,x,y){
  x=Math.round(x)-5;y=Math.round(y)-7
  ctx.save()
  const color=ctx.fillStyle
  ctx.fillStyle=background();ctx.fillRect(x-3,y-3,16,20)
  ctx.fillStyle=color
  axisGlyphs[i].forEach((row,j)=>{
    for(let k=0;k<5;k++)if(row&(16>>k))ctx.fillRect(x+2*k,y+2*j,2,2)
  })
  ctx.restore()
}
// Reference rings share the camera with the editable 3D processing stages.
function referenceAxes44(ctx,project){
 ctx.save()
 drawShell(ctx,project,[1,1,1],'#9897af',.58)
 for(let i=0;i<3;i++){
   const point=v=>project([0,1,2].map(j=>i===j?v:0))
   paintLine(ctx,[point(-1.15),point(1.15)],'#c1bfd3',1,[3,5])
   ctx.fillStyle='#fffdf7'
   axisGlyph(ctx,i,...point(1.25))
 }
 ctx.restore()
}
function arrow44(ctx,a,b,color,width=2){paintLine(ctx,[a,b],color,width);const dx=b[0]-a[0],dy=b[1]-a[1],len=Math.hypot(dx,dy);if(len<4)return;const ux=dx/len,uy=dy/len;paintLine(ctx,[[b[0]-ux*7-uy*3,b[1]-uy*7+ux*3],b,[b[0]-ux*7+uy*3,b[1]-uy*7-ux*3]],color,width);}
return {drawShell,axisGlyph,referenceAxes44,arrow44}
}
