// Bearings are clockwise from up. Region coordinates span the travel remaining outside the dead zone.
const stickNames={whole:'整体',ring:'圆环',sector:'自定义区域',four:'四向',eight:'八向'}
const stickDirections=['上','右上','右','右下','下','左下','左','左上']
// A radial range has one geometry. Its name follows the two handles even
// when an older profile retained the original preset name.
function stickRangeKind(s){
  if(!['whole','ring','inner','outer'].includes(s.kind))return s.kind
  const lo=s.lo??0,hi=s.hi??100
  return lo===0&&hi===100?'whole':'ring'
}
function stickSummary(ranges){
  const s=ranges[0]
  if(ranges.length===1)return s.direction!=null?stickDirections[s.direction]+'区':stickNames[stickRangeKind(s)]
  if(s.batch&&ranges.every(r=>r.batch===s.batch)&&ranges.length===(s.linked?4:s.preset==='eight'?8:4))return stickNames[s.preset]+'区域'
  return ranges.length+' 个范围'
}
const stickTurn=a=>(a%360+360)%360
const stickDelta=a=>stickTurn(a+180)-180
const stickClamp=(v,l,h)=>Math.max(l,Math.min(h,v))
function stickDomain([l,r,u,d]){
  const quarters=[r&&u,r&&d,l&&d,l&&u]
  const first=quarters.findIndex((v,i)=>v&&!quarters[(i+3)%4])
  return {start:Math.max(0,first)*90,span:quarters.filter(Boolean).length*90}
}
function stickSpec(kind,domain){
  if(kind==='sector'){
    const width=domain.span===90?45:90
    return {kind,lo:30,hi:100,start:domain.span===360?315:domain.start+(domain.span-width)/2,width}
  }
  return {kind,lo:kind==='ring'?50:0,hi:100}
}
// Both presets have four cardinal channels. The diagonal is the intersection
// of two channels. Keep older, explicitly assigned diagonal channels intact.
function stickPreset(kind,domain,legacy){
  if(!legacy){
    const batch=crypto.randomUUID(),overlap=kind==='eight'?45:0,result=[]
    const half=45+overlap/2
    for(let dir=0;dir<8;dir+=2){
      const center=domain.span===360?dir*45:domain.start+stickTurn(dir*45-domain.start)
      if(domain.span<360&&center>domain.start+domain.span)continue
      const start=domain.span===360?center-half:Math.max(domain.start,center-half)
      const end=domain.span===360?center+half:Math.min(domain.start+domain.span,center+half)
      result.push({kind:'sector',preset:kind,batch,direction:dir,linked:true,turn:0,
        start:domain.span===360?stickTurn(start):start,width:end-start,lo:30,hi:100})
    }
    return result
  }
  const n=kind==='four'?4:8,step=360/n
  const cuts=legacy?.cuts||Array.from({length:n},(_,i)=>(i-.5)*step)
  const batch=crypto.randomUUID(),result=[]
  for(let i=0;i<n;i++){
    let start=cuts[i],end=cuts[i+1]??cuts[0]+360
    if(domain.span<360){
      // Unwrap into the hardware's reachable arc before clipping.
      while(end<=domain.start){start+=360;end+=360}
      start=Math.max(start,domain.start)
      end=Math.min(end,domain.start+domain.span)
      if(end<=start)continue
    }
    result.push({kind:'sector',batch,preset:kind,direction:i*8/n,
      start:domain.span===360?stickTurn(start):start,width:end-start,
      lo:legacy?.lo??30,hi:legacy?.hi??100})
  }
  return result
}
// Storage is clockwise. The editor measures counterclockwise from up, so
// the first edge of Left is the final edge of Up, including across 0°.
const regionStart=s=>stickTurn(-s.start-s.width)
const regionEnd=s=>stickTurn(-s.start)||360

// Each seam is independent. Its overlap comes from the actual two endpoints,
// including when those endpoints belong to different actions.
function stickJoints(group,domain){
  const loop=domain.span===360
  const order=group.slice().sort((a,b)=>loop?a.direction-b.direction:a.start-b.start)
  const joints=[]
  for(let i=0;i<order.length-(loop?0:1);i++){
    const left=order[i],right=order[(i+1)%order.length]
    if(!left||!right||left===right||(right.direction-left.direction+8)%8!==2)continue
    const overlap=Math.max(0,stickDelta(left.start+left.width-right.start))
    joints.push({left,right,overlap})
  }
  return joints
}
function stickSolo(s,joints){
  return joints.reduce((width,j)=>width-(j.left===s||j.right===s?j.overlap:0),s.width)
}
function stickSeam(group,s,side,delta,domain){
  const joints=stickJoints(group,domain)
  const seam=joints.find(j=>side==='end'?j.left===s:j.right===s)
  if(!seam)return
  const {left,right,overlap}=seam
  const a=Math.max(0,stickSolo(left,joints)-5),b=Math.max(0,stickSolo(right,joints)-5)
  // Never move an opposite edge. In eight-way mode each side can consume
  // the diagonal before the neighbour has to fill any newly exposed travel.
  let end,start
  if(s.preset==='four'){
    end=start=stickClamp(delta,-a,b)
  }else if(side==='end'){
    end=stickClamp(delta,-a-overlap,Math.min(b,175-overlap))
    start=Math.min(0,end+overlap)
  }else{
    start=stickClamp(delta,Math.max(-a,overlap-175),b+overlap)
    end=Math.max(0,start-overlap)
  }
  left.width+=end
  right.start=domain.span===360?stickTurn(right.start+start):right.start+start
  right.width-=start
}
function stickRotateGroup(group,n){
  for(const v of group){
    v.turn=stickDelta(v.turn+n)
    v.start=stickTurn(v.start+n)
  }
}
function stickOverlapGroup(group,amount,domain){
  const joints=stickJoints(group,domain)
  if(!joints.length)return
  // A group adjustment centres each diagonal on its own seam.
  const limits=group.map(s=>{
    const adjacent=joints.filter(j=>j.left===s||j.right===s)
    const sum=adjacent.reduce((acc,j)=>acc+j.overlap,0)
    return (2*(s.width-5)-sum)/adjacent.length
  })
  const value=stickClamp(amount,0,Math.floor(2*Math.min(85,...limits))/2)
  for(const {left,right,overlap} of joints){
    const delta=(value-overlap)/2
    left.width+=delta
    right.start=domain.span===360?stickTurn(right.start-delta):right.start-delta
    right.width+=delta
  }
}
function stickExpand(specs,domain){
  return specs.flatMap(s=>s.cuts?stickPreset(s.kind,domain,s):[{lo:0,hi:100,...s,kind:stickRangeKind(s)}])
}
function stickSample(spec,r,angle,domain,active=false){
  const band=active&&spec.holdBand
  if(r<1e-6||r+1e-8<(band?band[0]:spec.lo)||r>(band?band[1]:spec.hi)+1e-8)return null
  if(spec.kind==='sector'&&spec.width<360){
    // Adjacent sectors share a line, deliberate overlaps share an area.
    const d=stickTurn(angle-spec.start)
    if(d>=spec.width&&d<360-1e-7){
      const endStop=domain.span<360&&Math.abs(stickDelta(angle-domain.start-domain.span))<1e-7
      if(!endStop||d>spec.width+1e-7)return null
    }
  }
  return {value:r/100,direction:spec.direction??Math.floor(stickTurn(angle+22.5)/45)%8}
}

function stickLayout(id){
  if(sticks.includes(id))return {range:[-1,1,-1,1]}
  const bundle=id.startsWith('group-')&&savedGroup(id)
  const group=bundle?.group
  if(!group||axisLine(group)||!(axisSeats(group)||group.shape==='pair'))return
  return {group,kind:bundle.kind,range:axisRange(group,id,bundle.kind)}
}
function directionRegions(kind,domain,reflected){
  const frame=domain.span<360?{arcOrigin:domain.start,arcReflected:reflected}:{}
  return stickPreset(kind,domain).map(spec=>({...spec,...frame}))
}
// Direction keys and mouse turns read the same calibrated input and regions.
function stickInput(id,params){
  const layout=stickLayout(id)
  if(!layout)return
  params??=settingsFor('in',id)
  const {group,range,kind=kindForPort(id)}=layout
  const transform=stickTransform(range,stickCalibrationState(JSON.stringify([kind,id,range])))
  const shape=stickShapeFor(params)
  const domain=stickDomain(transform.bounds(true,shape.on))
  const specs=stickExpand(params.stickRanges?.length?params.stickRanges:[stickSpec('whole',domain)],domain)
  const offset=id==='RS'?2:0
  return {range,domain,specs,reflected:shape.on&&transform.mirrored(),
    point:(x,y)=>stickShapePoint(...transform.convert(x,y,shape.on),shape),
    read:(axes,read)=>group?groupSample(group,read):[axes[offset]||0,axes[offset+1]||0]}
}

// Keep spatial tests separate from continuous strength. A change in reduction
// never moves a region's thresholds. Percentages here are physical percentages.
function stickShape(on=false,dead=0){
  return {on,form:'圆形',dead:[dead,0],end:[0,0]}
}
function stickShapeFor(p){
  // Older bindings kept their dead zone in threshold without an explicit switch.
  return p.stickShape||stickShape(true,p.stickRanges?.length?0:p.threshold??0)
}
function stickShapePoint(x,y,shape){
  const r=Math.min(100,Math.hypot(x,y)*100),a=stickTurn(Math.atan2(x,-y)*180/Math.PI)
  if(!shape.on||!r)return {r,a,value:r/100}
  function response(raw,dead,end){
    if(raw<=dead)return [0,0]
    const travel=(raw-dead)/(100-dead)
    const factor=end>dead&&raw<end?(raw-dead)/(end-dead):1
    return [travel,travel*factor]
  }
  if(shape.form==='逐轴'){
    const axes=stickXY(a,r).map((v,i)=>response(Math.abs(v),shape.dead[i],shape.end[i]).map(n=>n*Math.sign(v)))
    const [[u,fx],[v,fy]]=axes
    return {r:Math.hypot(u,v)*100,a:stickTurn(Math.atan2(u,-v)*180/Math.PI),
      value:Math.hypot(fx,fy),outputAngle:stickTurn(Math.atan2(fx,-fy)*180/Math.PI)}
  }
  const [travel,value]=response(r,stickBoundary(shape,shape.dead,a),stickBoundary(shape,shape.end,a))
  return {r:travel*100,a,value}
}
// Convert effective travel back to calibrated, physical coordinates. Reduction
// changes strength only, so it never enters the inverse used for region edges.
function stickBoundary(shape,limits,a){
  const [rx,ry]=limits
  if(shape.form==='圆形')return rx
  const [u,v]=stickXY(a,1)
  const term=(n,radius)=>Math.abs(n)<1e-9?0:radius?n/radius:Infinity
  return 1/Math.hypot(term(u,rx),term(v,ry))
}
function stickProjection(shape,domain){
  const split=shape.on&&shape.form==='逐轴'
  const dead=shape.on?shape.dead:[0,0]
  const linear=(d,r)=>1.6*(d+(100-d)*r/100)
  function point(a,r,side=0){
    if(!split){
      // A collapsed ellipse has length on the axis only. Its one-sided
      // limit is the unshaped radius, even right beside that axis.
      if(side&&shape.form==='椭圆'&&dead.includes(0))return stickXY(a,1.6*r)
      return stickXY(a,linear(stickBoundary(shape,dead,a),r))
    }
    const signs=stickXY(a+side*.001,1)
    return stickXY(a,r).map((v,i)=>Math.abs(signs[i])<1e-9?0:Math.sign(signs[i])*linear(dead[i],Math.abs(v)))
  }
  const xy=p=>p.map(n=>+n.toFixed(3)).join(' ')
  // A cardinal direction covers a strip when one axis is in its dead zone.
  // Shared cuts include the strip from the preceding quadrant. At a physical
  // stop only the reachable half exists, right up to the axis itself.
  const atStop=a=>split&&domain.span<360&&[domain.start,domain.start+domain.span].some(b=>Math.abs(stickDelta(b-a))<1e-7)
  const edgePoint=(a,r)=>point(a,r,!split||atStop(a)?0:-1)
  // Both the actual dead zone and the physical rim are exact conics.
  // Only intermediate travel and split axes need sampled contours.
  function ellipseEdge(a,w,r,reverse){
    const [rx,ry]=r===100?[160,160]:dead.map(n=>n*1.6)
    const at=angle=>xy(point(angle,r))
    const segment=angle=>'A'+rx+' '+ry+' 0 0 '+(+!reverse)+' '+at(angle)
    return 'M'+at(reverse?a+w:a)+segment(a+w/2)+segment(reverse?a:a+w)
  }
  // Angular travel along a circular or elliptical edge is known here.
  // Return its parametric angles so the scope can rasterize the edge once,
  // without asking the DOM to measure an SVG path for every pixel.
  function ring(a,w,r){
    if(!shape.on||shape.form==='圆形'||!split&&r===100){
      const radius=linear(dead[0],r)
      return [radius,radius,a,w]
    }
    if(split||r!==0||dead.includes(0))return null
    const [rx,ry]=dead.map(n=>n*1.6)
    const param=angle=>{
      const [x,y]=stickXY(angle,1)
      return Math.atan2(x/rx,-y/ry)*180/Math.PI
    }
    const start=param(a)
    return [rx,ry,start,w===360?360:stickTurn(param(a+w)-start)]
  }
  function arc(a,w,r,reverse=false){
    if(!shape.on||shape.form==='圆形'){
      const radius=linear(dead[0],r)
      return 'M'+xy(stickXY(a,radius))+stickArc(a,w,radius)
    }
    if(!split&&(r===100||r===0&&!dead.includes(0)))return ellipseEdge(a,w,r,reverse)
    const points=[edgePoint(a,r)]
    let t=a
    while(t<a+w){
      const next=Math.min(a+w,(Math.floor(t/90)+1)*90)
      // For a thin ellipse, uniform polar steps skip most of the curve
      // near its long axis. Sample both the physical and ellipse angles.
      const step=split?2:1
      const n=Math.ceil((next-t)/step)
      const angles=Array.from({length:n},(_,i)=>t+(next-t)*i/n)
      if(!split&&r<100&&Math.min(...dead)>0&&Math.max(...dead)>2*Math.min(...dead)){
        const [x,y]=dead
        for(let j=step;j<90;j+=step){
          const phi=(Math.floor(t/90)*90+j)*Math.PI/180
          const angle=t+stickTurn(Math.atan2(x*Math.sin(phi),y*Math.cos(phi))*180/Math.PI-t)
          if(angle<next)angles.push(angle)
        }
        angles.sort((a,b)=>a-b)
      }
      for(const angle of angles)points.push(point(angle,r,1))
      points.push(point(next,r,-1))
      t=next
    }
    if(atStop(a+w)||!split&&dead.includes(0))points.push(edgePoint(a+w,r))
    if(reverse)points.reverse()
    return 'M'+points.map(xy).join('L')
  }
  const ray=(a,l,h)=>'M'+xy(edgePoint(a,l))+'L'+xy(edgePoint(a,h))
  const area=(a,w,l,h)=>{
    if(!shape.on||shape.form==='圆形')return stickArea(a,w,linear(dead[0],l),linear(dead[0],h))
    return arc(a,w,h)+'L'+arc(a,w,l,true).slice(1)+'Z'
  }
  // For independent axes the inverse can extend outside the physical gate.
  // Locate the draggable end on its ray, not by scaling it towards (0,0).
  function grip(a,r){
    const p=point(a,r)
    if(!split||Math.hypot(...p)<=160)return p
    const [x,y]=point(a,0),dx=p[0]-x,dy=p[1]-y
    const c=x*x+y*y-160*160
    if(c>=0)return stickXY(a,160)
    const dot=x*dx+y*dy
    const t=-c/(dot+Math.sqrt(dot*dot-c*(dx*dx+dy*dy)))
    return [x+dx*t,y+dy*t]
  }
  const hasDead=dead[0]>0||shape.form!=='圆形'&&dead[1]>0
  return {point,grip,arc,ray,area,ring,split,hasDead}
}
function stickEllipse(x,y,cls=''){
  if(!x&&!y)return ''
  // SVG omits an ellipse with a zero radius. Keep the other axis visible.
  if(!x||!y)return '<path class="'+cls+'" d="M'+(-x)+' '+(-y)+'L'+x+' '+y+'"/>'
  return '<ellipse class="'+cls+'" rx="'+x+'" ry="'+y+'"/>'
}
function stickOverlay(shape){
  if(!shape.on)return ''
  const [x,y]=shape.dead.map(d=>d*1.6),[u,v]=shape.end.map(d=>d*1.6)
  const split=shape.form==='逐轴',circle=shape.form==='圆形'
  const ellipse=(a,b)=>stickEllipse(a,circle?a:b)
  const rect=(a,b)=>'<rect x="'+(-a)+'" y="'+(-b)+'" width="'+2*a+'" height="'+2*b+'"/>'
  const center=split&&x&&y?rect(x,y):ellipse(x,y)
  let fade=''
  if(split){
    if(u>x)fade+='<path stroke="none" d="M'+x+' -160H'+u+'V160H'+x+'Z M-'+x+' -160H-'+u+'V160H-'+x+'Z"/><path d="M'+u+' -160v320M-'+u+' -160v320"/>'
    if(v>y)fade+='<path stroke="none" d="M-160 '+y+'V'+v+'H160V'+y+'Z M-160 -'+y+'V-'+v+'H160V-'+y+'Z"/><path d="M-160 '+v+'h320M-160 -'+v+'h320"/>'
  }else if(u>x||!circle&&v>y)fade=ellipse(u,v)
  return '<g class="softRange">'+fade+'</g><g class="deadCore">'+center+'</g>'
}
function stickShapeMarkup(direction){
  return `<div class="shapeRack" hidden>
    <div class="shapeTabs" role="group" aria-label="处理参数"><button data-param="dead">${instrumentGlyph('dead')}<span>死区</span></button><button data-param="end">${instrumentGlyph('reduction')}<span>缩减</span></button><button data-param="direction">${stickIcon('whole')}<span>方向校正</span></button><button data-param="custom" hidden>${instrumentGlyph('custom')}<span>自定义</span></button></div>
    <div class="scriptBody" hidden></div>
    ${direction}
    <section class="mode-section31"><h3>形状</h3>
      <div class="rotary-face27">
        <button class="rotary-handle27" role="slider" aria-label="整形方式旋转选择器" aria-valuemin="0" aria-valuemax="2"><canvas aria-hidden="true"></canvas></button>
        ${['圆形','椭圆','逐轴'].map((v,i)=>'<button class="detent27 detent27-'+i+'" data-form="'+v+'">'+v+'</button>').join('')}
      </div>
    </section>
    <section><h3 class="shapeTitle"></h3><div class="shapeFields">
      ${[0,1].map(i=>'<div><canvas tabindex="0" role="slider"></canvas><div class="poseParam"><span></span><label><input type="number" min="0" step="1">%</label></div></div>').join('')}
    </div></section><p class="shapeNote"></p>
  </div>`
}
function stickShaper(q,plot,domain,save,orient,motion){
  const root=q('.shapeRack'),toggle=q('.shapeSwitch'),art=q('.stickArt')
  const forms=['圆形','椭圆','逐轴'],knobs=[...root.querySelectorAll('.rotary-handle27,.shapeFields canvas')]
  const inputs=[...root.querySelectorAll('.shapeFields input')]
  let shape,param='dead',drag
  function update(i,value){
    if(!Number.isFinite(value))return draw()
    if(i===-1){
      if(shape.form==='圆形'){
        shape.end[1]=shape.end[0];shape.dead[1]=shape.dead[0]
      }
      const form=forms[stickClamp(Math.round(value),0,2)]
      if(form===shape.form)return
      motion.change(()=>{shape.form=form;save(shape);draw()},true)
      return
    }else{
      const n=stickClamp(Math.round(value),0,param==='dead'?99:100)
      shape[param][i]=n
    }
    save(shape);draw()
  }
  const clearEntry=()=>root.closest('.gyroDesk')?.querySelector('.scriptEntry')?.remove()
  function draw(){
    clearEntry()
    const [ux,uy]=stickXY(domain.start+domain.span/2,1)
    const configured=!!shape.customFilters?.length
    root.querySelector('[data-param=custom]').hidden=!configured
    if(!configured){
      if(param==='custom')param='dead'
      const owner=shape
      scriptEntry(root.closest('.gyroDesk'),{library:filterLibrary,target:'stick',dimension:2,notify:layoutNotice,
        add:entry=>{
          if(owner!==shape||root.hidden)return
          shape.customFilters=[entry]
          save(shape,true)
          param='custom';orient(false)
        }})
    }
    const single=shape.form==='圆形',dead=param==='dead'
    for(const b of root.querySelectorAll('[data-param]'))b.ariaPressed=String(param===b.dataset.param)
    for(const b of root.querySelectorAll('[data-form]'))b.ariaPressed=String(shape.form===b.dataset.form)
    root.classList.toggle('bypassed',!shape.on)
    root.classList.toggle('orienting',param==='direction')
    const custom=param==='custom',body=root.querySelector('.scriptBody')
    root.classList.toggle('scripting',custom)
    body.hidden=!custom
    q('.stickScreen .scriptVisual')?.remove()
    if(!custom)body.replaceChildren()
    if(custom){
      art.replaceChildren()
      q('.stickGuide').textContent=shape.on?'白点为校正后位置，粉点为整形后位置':'二维整形已关闭 · 参数保留，信号直接通过'
      q('.stickName').textContent='二维整形'
      mountScriptRack(body,{library:filterLibrary,target:'stick',dimension:2,stage:shape,plot:q('.stickScreen'),
        hint:'死区决定区域位置，缩减和最终输出只改变强度。同一阶段按列表顺序执行。',
        disabled:!shape.on,notify:layoutNotice,commit:rows=>{
          if(rows.length)shape.customFilters=rows
          else delete shape.customFilters
          save(shape,true)
          if(!rows.length){param='dead';orient(false)}
        }})
      return
    }
    if(param==='direction')return
    q('.shapeFields').classList.toggle('perAxis',!single)
    q('.shapeTitle').textContent=single?(dead?'死区半径':'缩减终点'):(dead?'分轴死区':'分轴缩减终点')
    q('.shapeNote').textContent=dead?'死区内无输入，剩余行程按 0–100% 计算。':'终点高于死区时，强度逐渐恢复。'
    knobs.forEach((knob,j)=>{
      const i=j-1,v=j?shape[param][i]:forms.indexOf(shape.form),max=j?(dead?99:100):2
      const a=(2*v/max-1)*(j?Math.PI*.75:Math.PI/3)
      paintFocusDial(j?knob:knob.querySelector('canvas'),!j,Math.cos(a),Math.sin(a))
      knob.setAttribute('aria-valuenow',v)
      knob.setAttribute('aria-valuetext',j?v+'%':shape.form)
      if(j){
        const f=inputs[i],name=single?'整体':i?'Y':'X'
        knob.parentNode.hidden=single&&i===1
        knob.setAttribute('aria-label',name+q('.shapeTitle').textContent)
        knob.setAttribute('aria-valuemin',0);knob.setAttribute('aria-valuemax',max)
        f.setAttribute('aria-label',name+q('.shapeTitle').textContent)
        f.closest('.poseParam').querySelector('span').textContent=name
        f.value=v;f.max=max
      }
    })
    const limits=k=>{
      const x=shape[k][0]*1.6,y=single?x:shape[k][1]*1.6
      const cls=param===k?'current':'reference'
      if(shape.form==='逐轴')return '<path class="'+cls+'" d="M'+x+' -160v320M-'+x+' -160v320M-160 '+y+'h320M-160 -'+y+'h320"/>'
      if(cls==='current'&&x&&y)return stickEllipse(x,y,'shapeFill')+scopeArt.ring(0,0,x,y)
      return stickEllipse(x,y,cls)
    }
    let html='<g class="shapeLines" clip-path="url(#stickActive)">'+limits('dead')+(param==='end'||shape.end[0]||!single&&shape.end[1]?limits('end'):'')+'</g>'
    shape[param].forEach((v,i)=>{
      if(single&&i)return
      const sign=(i?uy:ux)<-1e-6?-1:1
      const x=i?0:v*1.6*sign,y=i?v*1.6*sign:0
      html+='<g class="stickHandle" data-shape="'+i+'" transform="translate('+x+' '+y+')"><rect x="-14" y="-14" width="28" height="28" fill="transparent"/>'+scopeArt.grip()+'</g>'
    })
    art.innerHTML=html
    q('.stickGuide').textContent=shape.on?'拖动边界调节　·　白点为原始位置，粉点为整形后位置':'二维整形已关闭　·　参数保留，信号直接通过'
    q('.stickName').textContent='二维整形'
    root.classList.toggle('bypassed',!shape.on)
  }
  toggle.onclick=()=>{
    shape.on=!shape.on;toggle.ariaPressed=String(shape.on)
    save(shape)
    if(!root.hidden)draw()
  }
  root.onclick=e=>{
    const b=e.target.closest('button')
    if(b?.dataset.form)update(-1,forms.indexOf(b.dataset.form))
    const next=b?.dataset.param
    if(next&&next!==param){
      motion.change(()=>{param=next;orient(param==='direction')},param!=='direction'&&next!=='direction')
    }
  }
  inputs.forEach((f,i)=>{
    f.onchange=()=>update(i,f.valueAsNumber)
    f.onkeydown=e=>{if(e.key==='Enter')f.blur()}
  })
  knobs.forEach((k,j)=>{
    const i=j-1,read=()=>j?shape[param][i]:forms.indexOf(shape.form)
    k.onkeydown=e=>{
      if(!/^Arrow|^Home$|^End$/.test(e.key))return
      e.preventDefault();e.stopPropagation()
      update(i,e.key==='Home'?0:e.key==='End'?+k.getAttribute('aria-valuemax'):read()+(/Right|Up/.test(e.key)?1:-1))
    }
    k.onwheel=e=>{e.preventDefault();e.stopPropagation();update(i,read()-Math.sign(e.deltaY))}
    k.onpointerdown=e=>{
      if(e.button!==0)return
      const start=read()
      k.setPointerCapture(e.pointerId)
      k.onpointermove=m=>{
        if(k.hasPointerCapture(m.pointerId))update(i,start+(e.clientY-m.clientY)/(j?m.shiftKey?6:1.5:24))
      }
    }
  })
  function move(e){
    const p=new DOMPoint(e.clientX,e.clientY).matrixTransform(plot.getScreenCTM().inverse())
    update(drag,shape.form==='圆形'?Math.hypot(p.x,p.y)/1.6:Math.abs(drag?p.y:p.x)/1.6)
  }
  plot.addEventListener('pointerdown',e=>{
    if(root.hidden||param==='direction'||param==='custom'||e.button!==0||!e.isPrimary)return
    e.preventDefault()
    const p=new DOMPoint(e.clientX,e.clientY).matrixTransform(plot.getScreenCTM().inverse())
    drag=+(e.target.closest('[data-shape]')?.dataset.shape??(shape.form==='圆形'||Math.abs(p.x)>Math.abs(p.y)?0:1))
    plot.setPointerCapture(e.pointerId);move(e)
  })
  plot.addEventListener('pointermove',e=>{if(drag!=null&&plot.hasPointerCapture(e.pointerId))move(e)})
  plot.addEventListener('lostpointercapture',()=>{drag=null})
  return next=>{clearEntry();shape=next;toggle.ariaPressed=String(shape.on);if(!root.hidden)draw()}
}

// Calibration is local to this profile's device layout. Only live physical
// samples can set the center and end stops, never a demonstration sweep.
// Use the same calibration, orientation and bounds in the editor and live routing.
function stickTransform(range,state){
  const step=range.every(Boolean)?1:90
  const angle=()=>state.angle||0
  function rotate(x,y,deg){
    const a=deg*Math.PI/180
    return [x*Math.cos(a)-y*Math.sin(a),x*Math.sin(a)+y*Math.cos(a)].map(v=>Math.abs(v)<1e-10?0:v)
  }
  function orient(x,y){
    if(state.swap)[x,y]=[y,x]
    return [state.flipX?-x:x,state.flipY?-y:y]
  }
  function bounds(rotated=true,enabled=true){
    if(!enabled)return range
    const corners=[orient(range[0],range[2]),orient(range[1],range[3])].map(v=>rotated&&step===90?rotate(...v,angle()):v)
    return [0,1].flatMap(i=>[Math.min(corners[0][i],corners[1][i]),Math.max(corners[0][i],corners[1][i])])
  }
  function convert(x,y,enabled=true){
    const value=[x,y].map((v,i)=>{
      const diff=v-state.center[i],side=2*i+(diff>0?1:0)
      return range[side]?diff/state.ends[side]:0
    })
    if(!enabled)return limitAxes(range,...value)
    return rotate(...limitAxes(bounds(false),...orient(...value)),angle())
  }
  const mirrored=()=>[state.swap,state.flipX,state.flipY].filter(Boolean).length%2===1
  return {angle,step,rotate,bounds,convert,mirrored}
}
function stickCalibrationState(key){
  const defaults=()=>({center:[0,0],ends:[1,1,1,1],angle:0,swap:false,flipX:false,flipY:false})
  return profile().stickCalibration?.[key]||defaults()
}
function stickCalibration(q,button,key,range,changed){
  const state=stickCalibrationState(key)
  const note=q('.calNote'),start=q('.calStart'),options=[...detail.querySelectorAll('[data-correction]')]
  let recording=null
  axisPolarity.mount(q('.axisFlip'))
  const rotateField=q('.axisRotate input'),dial=q('.axisRotate canvas')
  const {angle,step,rotate,bounds,convert,mirrored}=stickTransform(range,state)
  function turn(n){
    if(!Number.isFinite(n))return update()
    state.angle=stickClamp(Math.round(n/step)*step,-180,180)
    saveState()
  }
  Object.assign(rotateField,{min:-180,max:180,step})
  dial.setAttribute('aria-label','整体偏移角旋钮')
  dial.setAttribute('aria-valuemin','-180');dial.setAttribute('aria-valuemax','180')
  rotateField.onchange=()=>turn(-rotateField.valueAsNumber)
  rotateField.onkeydown=e=>{if(e.key==='Enter')rotateField.blur()}
  dial.onkeydown=e=>{
    if(!/^Arrow/.test(e.key))return
    e.preventDefault();e.stopPropagation();turn(angle()-(/Right|Up/.test(e.key)?step:-step))
  }
  dial.onwheel=e=>{e.preventDefault();e.stopPropagation();turn(angle()+Math.sign(e.deltaY)*step)}
  dial.onpointerdown=e=>{
    if(e.button!==0)return
    dial.setPointerCapture(e.pointerId)
    const start=angle()
    dial.onpointermove=m=>{if(dial.hasPointerCapture(m.pointerId))turn(start-(e.clientY-m.clientY)*(m.shiftKey?.25:2))}
  }
  function update(text){
    for(const b of options){
      const active=String(!!state[b.dataset.correction])
      if(b.role==='switch')b.ariaChecked=active
      else b.ariaPressed=active
    }
    rotateField.value=-angle()
    dial.setAttribute('aria-valuenow',-angle())
    const a=angle()*Math.PI/180
    paintFocusDial(dial,false,Math.cos(a),Math.sin(a))
    note.textContent=text||'校准仅影响此配置。请松开摇杆再开始。'
    start.textContent=recording?'完成校准':'校准行程'
    start.ariaPressed=String(!!recording)
  }
  function saveState(text){
    ;(profile().stickCalibration??={})[key]=state
    save();update(text);changed()
  }
  for(const b of options)b.onclick=()=>{
    state[b.dataset.correction]=!state[b.dataset.correction]
    saveState()
  }
  start.onclick=()=>{
    if(recording){
      if(recording.ends.some((v,i)=>range[i]&&v<.25)){
        update('行程不足，请推到每个可用方向的尽头。')
        return
      }
      Object.assign(state,recording)
      recording=null
      saveState('已记录中心和各方向的最大行程。')
    }else{
      if(!connected||button.dataset.manual)return update('请先连接手柄并结束演示。')
      const center=[button.stickX||0,button.stickY||0]
      if(Math.hypot(...center)>.25)return update('请松开摇杆，再开始校准。')
      recording={center,ends:[0,0,0,0]}
      update('推到各方向尽头后，点击完成校准。')
    }
  }
  q('.calReset').onclick=()=>{
    recording=null;Object.assign(state,{center:[0,0],ends:[1,1,1,1]})
    saveState('已恢复默认行程。')
  }
  q('.directionReset').onclick=()=>{
    Object.assign(state,{swap:false,flipX:false,flipY:false,angle:0})
    saveState('已恢复默认方向。')
  }
  update()
  function reverse(x,y,enabled=true){
    if(enabled){
    ;[x,y]=rotate(x,y,-angle())
    if(state.flipX)x=-x
    if(state.flipY)y=-y
    if(state.swap)[x,y]=[y,x]
    }
    return [x,y].map((v,i)=>state.center[i]+v*state.ends[2*i+(v>0?1:0)])
  }
  return {bounds,convert,reverse,turn,angle,mirrored,record(x,y){
    if(!recording||button.dataset.manual||!connected)return
    ;[x,y].forEach((v,i)=>{
      const d=v-recording.center[i],j=2*i+(d>0?1:0)
      recording.ends[j]=Math.max(recording.ends[j],Math.abs(d))
    })
  }}
}
