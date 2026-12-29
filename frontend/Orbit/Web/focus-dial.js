// The cap sits above a stepped base, as on the original input device.
function paintFocusDial(canvas,selector,cos,sin){
  const size=41
  if(canvas.width!==size)canvas.width=canvas.height=size
  const ctx=canvas.getContext('2d')
  const ink='#191820',light='#fffdf7',edge='#d8d7cd',mark='#ff719a'
  ctx.clearRect(0,0,size,size)
  for(let y=-20;y<=20;y++)for(let x=-20;x<=20;x++){
    const face=Math.hypot(x,y+2),base=Math.hypot(x,y-1.5)
    if(face>18.5&&base>18.5)continue
    let paint=ink
    if(face<16.9){
      paint=Math.hypot(x+.5,y+4)>16.8?edge:light
      const u=Math.abs(x*cos+(y+2)*sin),v=x*sin-(y+2)*cos
      if(selector){
        if(u<=5.1&&Math.abs(v)<=14.5)paint=ink
        if(u<=3.1&&Math.abs(v)<=12.5)paint=v>=6?mark:light
      }else{
        if(face>12.6&&face<13.75)paint='#c5c4bd'
        if(u<=1.8&&v>=3&&v<=16.5)paint=ink
        if(u<=1.8&&v>=12&&v<=16.5)paint=mark
      }
    }
    ctx.fillStyle=paint
    ctx.fillRect(x+20,y+20,1,1)
  }
}
// Keep the input's native focus, arrow keys, limits and accessible name.
// Pointer and wheel adjustments feed the same value as typing in the LCD.
function mountFocusDial(field,change,ticks=false){
  const slider=field.querySelector('input[type=range]')
  const number=field.querySelector('input[type=number]')
  const canvas=document.createElement('canvas')
  canvas.setAttribute('aria-hidden','true')
  const body=document.createElement('div')
  body.className='focusDial'
  if(ticks)body.classList.add('ticked')
  body.title='上下拖动或滚轮调节，Shift 精调'
  slider.before(body)
  body.append(canvas,slider)
  slider.setAttribute('aria-label',number.getAttribute('aria-label')+'旋钮')
  const low=+slider.min,high=+slider.max,step=+slider.step
  canvas.paint=()=>{
    const a=((slider.valueAsNumber-low)/(high-low)*2-1)*.75*Math.PI
    if(a===canvas.angle)return
    canvas.angle=a
    paintFocusDial(canvas,false,Math.cos(a),Math.sin(a))
  }
  function adjust(value){
    slider.value=value
    change(slider)
  }
  slider.onpointerdown=e=>{
    if(e.button||!e.isPrimary)return
    e.preventDefault()
    slider.focus({preventScroll:true})
    const start=slider.valueAsNumber
    slider.setPointerCapture(e.pointerId)
    const scale=body.getBoundingClientRect().height/body.offsetHeight
    slider.onpointermove=m=>{
      if(!slider.hasPointerCapture(m.pointerId))return
      adjust(start+(e.clientY-m.clientY)*(high-low)/(150*scale)*(m.shiftKey?.1:1))
    }
  }
  slider.onwheel=e=>{
    e.preventDefault();e.stopPropagation()
    adjust(slider.valueAsNumber-Math.sign(e.deltaY)*(e.shiftKey?step:Math.max(step,Math.round((high-low)/200))))
  }
}
