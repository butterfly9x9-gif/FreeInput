// F8 compares the two finishes on the same live controls.
document.body.classList.add('pixelParts')
function switchArt(){document.body.classList.toggle('pixelParts')}
window.addEventListener('keydown',e=>{
  if(e.key==='F8'&&!e.repeat){e.preventDefault();switchArt()}
})
const dialObserver=new MutationObserver(list=>{
  for(const {target} of list)paintDial(target)
})
function paintDial(button){
  const selector=button.matches('.rotary-handle27,.mode-handle52')
  const c=button.querySelector('canvas')
  if(!c)return
  const ctx=c.getContext('2d')
  let angle=parseFloat(button.style.getPropertyValue(button.matches('.rotary-handle27')?'--detent':'--angle'))||0
  if(button.dataset.knob?.match(/^stages\./)&&+button.dataset.max===thresholdMax)
    angle=-135+270*Math.log1p(+button.getAttribute('aria-valuenow'))/Math.log1p(thresholdMax)
  if(+button.dataset.max===thresholdMax&&button.firstElementChild?.tagName==='I')
    button.firstElementChild.style.transform='rotate('+angle+'deg)'
  const a=angle*Math.PI/180,cos=Math.cos(a),sin=Math.sin(a)
  const ink='#191820',white='#fffdf7',shade='#d2cfc2',pink='#ff719a'
  if(document.body.classList.contains('paired')){
    paintFocusDial(c,selector,cos,sin)
    return
  }
  if(c.width!==29)c.width=c.height=29
  ctx.clearRect(0,0,29,29)
  for(let y=-14;y<=14;y++)for(let x=-14;x<=14;x++){
    const r=Math.hypot(x+1,y+1),back=Math.hypot(x,y-1)
    if(r>13.35&&back>13.35)continue
    let color=ink
    if(r<=12.05){
      color=Math.hypot(x+1.7,y+2.7)>12.2?shade:white
      const u=(x+1)*cos+(y+1)*sin,v=(x+1)*sin-(y+1)*cos
      if(selector){
        if(Math.abs(u)<4&&Math.abs(v)<10.8)color=ink
        if(Math.abs(u)<2.6&&Math.abs(v)<9.4)color=v>4?pink:'#ebe9dd'
      }else{
        if(Math.abs(u)<1.4&&v>=2&&v<=11)color=ink
        if(Math.abs(u)<1.4&&v>=8.5&&v<=11)color=pink
      }
    }
    ctx.fillStyle=color;ctx.fillRect(x+14,y+14,1,1)
  }
}
function drawParts(){
  dialObserver.disconnect()
  for(const b of $$('.controlbody9 button.knob,.controlbody9 .rotary-handle27,.controlbody9 button.mode-handle52')){
    if(!b.querySelector('canvas'))b.insertAdjacentHTML('beforeend','<canvas width="29" height="29" aria-hidden="true" class="dialArt"></canvas>')
    paintDial(b)
    dialObserver.observe(b,{attributes:true,attributeFilter:['style','aria-valuenow']})
  }
  for(const grip of $$('.range49 .grip47')){
    if(grip.querySelector('.sliderArt'))continue
    grip.insertAdjacentHTML('beforeend',rangeGripArt)
  }
}
function pixelPoint(ctx,x,y){scopeArt.point(ctx,x,y)}
// Quantize only the visible solid traces. Controls and hit testing use the unsnapped path.
const lineArt=paintLine
paintLine=function(ctx,points,color,width=1,dash=[]){
  if(!document.body.classList.contains('pixelParts')||dash.length||width<1.2||points.length<2)
    return lineArt(ctx,points,color,width,dash)
  const grid=2
  ctx.save()
  ctx.fillStyle=color
  ctx.beginPath()
  ctx.moveTo(...points[0])
  for(let i=1;i<points.length;i++)ctx.lineTo(...points[i])
  scopeArt.raster(points,(x,y)=>ctx.fillRect(x-1,y-1,grid,grid),grid)
  ctx.restore()
}
