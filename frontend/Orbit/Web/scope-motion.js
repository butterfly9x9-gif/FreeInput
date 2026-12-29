// Shared by the gyro canvas and the rasterised stick scope. The two clocks
// use the same release, scatter and gather paths at different speeds.
const scopeMotion={stage:1550,shape:760}

function sample6(canvas,minAlpha=0){
  const {width:w,height:h}=canvas
  const {data}=canvas.getContext('2d').getImageData(0,0,w,h)
  const points=[],step=Math.max(2,Math.floor(w/220))
  for(let y=0;y<h;y+=step)for(let x=0;x<w;x+=step){
    const k=(y*w+x)*4
    if(data[k+3]>=minAlpha&&Math.max(data[k],data[k+1],data[k+2])>90)
      points.push({x:x/w,y:y/h,color:'rgb('+data[k]+','+data[k+1]+','+data[k+2]+')'})
  }
  const stride=Math.ceil(points.length/7200)
  return stride>1?points.filter((_,i)=>i%stride===0):points
}

// The same particle path can composite an isolated layer over stationary axes.
function paintMorph6(ctx,c,w,h,t,age,wholeFrame){
  if(!t.to){
    t.to=sample6(c,t.minAlpha)
    t.target=document.createElement('canvas')
    t.target.width=c.width
    t.target.height=c.height
    t.target.getContext('2d').drawImage(c,0,0)
    const count=Math.max(t.from.length,t.to.length)
    t.motion=Array.from({length:count},()=>({
      dx:(Math.random()-.5)*90,dy:(Math.random()-.5)*75,
      delay:Math.random()*190,phase:Math.random()*6.28,size:1.2+Math.random()*1.3
    }))
  }
  const smooth=x=>{x=Math.max(0,Math.min(1,x));return x*x*(3-2*x)}
  if(wholeFrame)ctx.clearRect(0,0,w,h)
  const release=smooth(age/430),gather=smooth((age-1080)/470)
  ctx.globalAlpha=1-release
  ctx.drawImage(t.old,0,0,w,h)
  ctx.globalAlpha=1
  for(let i=0;i<t.motion.length;i++){
    const a=t.from[i%Math.max(1,t.from.length)]||{x:.5,y:.5,color:'#86c3ff'}
    const b=t.to[i%Math.max(1,t.to.length)]||a,m=t.motion[i]
    const u=smooth((age-230-m.delay)/(1050-m.delay))
    const spread=Math.sin(Math.PI*u),jitter=Math.sin(age*.005+m.phase)*spread
    ctx.globalAlpha=release*(1-gather)
    ctx.fillStyle=u<.48?a.color:b.color
    ctx.fillRect((a.x+(b.x-a.x)*u)*w+(m.dx+jitter*8)*spread,
      (a.y+(b.y-a.y)*u)*h+(m.dy+jitter*6)*spread,m.size,m.size)
  }
  ctx.globalAlpha=gather
  ctx.drawImage(t.target,0,0,w,h)
  ctx.globalAlpha=1
  c.dataset.transition=age<430?'release':age<1080?'morph':'gather'
}
