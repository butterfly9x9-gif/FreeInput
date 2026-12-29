// Behavior-local output instruments. All samples stay inside the preview.
const analogOutput=(()=>{
  const kinds={mouse:'鼠标移动',stick:'虚拟摇杆',axis:'单轴',trigger:'线性扳机',imu:'虚拟陀螺仪'}
  const spaces={local_yaw:'本地偏航',local_roll:'本地横滚',world:'世界',player:'玩家'}
  const routes={xy:'整体',split:'分轴'}
  const axes=['x','y']
  const modes={speed:'速度',fixed:'固定量',angle:'视角移动',continuous:'连续值',raw:'穿透',match:'指定空间'}
  const clamp=(x,min=0,max=1)=>Math.max(min,Math.min(max,x))
  const round=n=>Math.round(n*100)/100
  // Keep imported whole percentages exact. New dials use tenths as before.
  const gainFields=['scale','scaleX','scaleY']
  const asGain=percent=>percent>=1?percent/100:.1
  const gain=(p,key='scale')=>asGain(p[key]??p.scale??100)
  const gainText=n=>n.toFixed(Number.isInteger(n*10)?1:2)
  // Speed can split into two response curves. View gains always share one calibration.
  const viewRoute=p=>p.viewRoute??(p.verticalPercent!=null&&p.verticalPercent!==100?'split':'xy')
  function viewGains(p){
    const common=gain(p)
    if(viewRoute(p)!=='split')return [common,common]
    const y=p.scaleY??common*(p.verticalPercent??100)
    return [gain(p,'scaleX'),asGain(y)]
  }
  function setViewRoute(p,route){
    if(route==='split'){
      const [x,y]=viewGains(p)
      p.scaleX??=Math.round(x*100)
      p.scaleY??=Math.round(y*100)
    }
    p.viewRoute=route
    delete p.verticalPercent
  }
  function gainLabel(p){
    const [x,y]=viewGains(p)
    return viewRoute(p)==='split'?'X '+gainText(x)+'× / Y '+gainText(y)+'×':gainText(x)+'×'
  }
  const kind=b=>b.matches('.mouse7')?'mouse':b.matches('.stick')?'stick':b.matches('.gyro')?'imu':
    b.matches('.travel')?'trigger':b.matches('.rail')?'axis':null

  function defaults(type){
    if(type==='imu')return {type,imuMode:'raw',space:'local_yaw',reverseH:false,reverseV:false}
    return {type,route:type==='trigger'||type==='axis'?'x':'xy',paths:{}}
  }
  function defaultBinding(id){
    if(!id.includes(' / '))return
    const [device,name]=id.split(' / ')
    const type=device==='鼠标'&&name==='移动'?'mouse':
      device==='键盘'||device==='鼠标'?null:
      name==='陀螺仪'?'imu':['LS','RS'].includes(name)?'stick':
      ['LT','RT','L2','R2'].includes(name)?'trigger':null
    if(!type)return
    const a=defaults(type)
    if(type!=='imu')path(a)
    return a
  }
  const responseDefaults=()=>({reverseX:false,reverseY:false,nodes:[{x:.5,y:.5}],smooth:false,inverse:false})
  const mousePath=()=>({mode:'speed',speed:1200,counts:12000,scale:100,x:100,y:0,...responseDefaults()})
  const axisPath=()=>({mode:'continuous',limit:100,x:100,y:0,...responseDefaults()})
  const stickPath=()=>({...axisPath(),full:360})
  const newPath=type=>type==='mouse'?mousePath():type==='stick'?stickPath():axisPath()
  function path(a,route=a.route??'xy'){
    if(route==='split')return a.paths[a.editAxis]
    return a.paths[route]??=newPath(a.type)
  }
  // Before the shared XY target, both single-axis routes stored their distance in x.
  function fixedVector(a,p){
    return a.route==='y'?[0,p.x]:[p.x,a.route==='xy'?p.y:0]
  }
  // The axis being edited never gates the other axis. Seed both curves once.
  function prepareSplit(a){
    a.editAxis??='x'
    for(const axis of axes){
      a.paths[axis]??=structuredClone(a.paths.xy)
      a.paths[axis].mode=a.type==='mouse'?'speed':'continuous'
    }
  }
  // Displacements use the XY path while retaining the previous speed route.
  function motionPath(a,mode,route){
    if(mode==='fixed'||mode==='angle'){
      if(a.route!=='xy')a.continuousRoute=a.route
      a.route='xy'
    }else{
      path(a).mode=mode
      a.route=route??a.continuousRoute??'xy'
      delete a.continuousRoute
      if(a.route==='split')prepareSplit(a)
    }
    const p=path(a)
    p.mode=mode
    return p
  }
  function loadStick(a){
    const old=path(a)
    if(axes.includes(a.route)&&old.mode==='fixed'){
      const [x,y]=fixedVector(a,old)
      Object.assign(motionPath(a,'fixed'),{x,y})
    }
    const key=old.mode==='fixed'?'continuousRoute':'route'
    if(axes.includes(a[key])){
      // A missing axis in an older single-axis mapping starts at zero.
      a.editAxis=a[key]
      a[key]='split'
      a.paths.xy??=structuredClone(old)
      const other=a.editAxis==='x'?'y':'x'
      a.paths[other]??={...structuredClone(a.paths.xy),limit:0}
    }
    for(const [route,p] of Object.entries(a.paths)){
      if(route!=='xy'||a.route!=='xy')p.mode='continuous'
    }
  }
  function describe(a){
    if(a.type==='imu')return a.imuMode==='raw'?'穿透':spaces[a.space]
    const p=path(a)
    if(a.type==='mouse'&&a.route==='split')return '分轴 · X '+a.paths.x.speed+' / Y '+a.paths.y.speed+' count/s'
    if(a.type==='stick'&&p.mode==='fixed')return fixedVector(a,p).join(' / ')+'%'
    const prefix=a.type==='stick'&&a.route!=='xy'?'分轴 · ':''
    return prefix+(p.mode==='speed'?p.speed+' count/s':p.mode==='angle'?p.counts+' count/360° · '+gainLabel(p):
      p.mode==='fixed'?(a.route==='xy'?p.x+' / '+p.y:p.x)+(a.type==='mouse'?' count':'%'):'连续值')
  }
  // Relative angles already express a turn. Only absolute bearings have an
  // entry event (previous === null) and an optional sweep while held.
  function viewCounts(p,x,y){
    const [gx,gy]=viewGains(p)
    return [x*p.counts*gx/360,y*p.counts*gy/360]
  }
  function projectDirection(p,bearing,previous=null){
    if(bearing==null||previous!=null&&p.angleFlags?.followTurn===false)return [0,0]
    const delta=((bearing-(previous??0))%360+540)%360-180
    const degrees=delta===-180&&previous==null?180:delta
    return viewCounts(p,degrees,0)
  }
  // A normalized source never goes through the game's angular calibration.
  function project(a,p,x,y,angular){
    if(p.mode==='fixed')return fixedVector(a,p)
    if(p.mode==='angle')return viewCounts(p,x,y)
    if(a.type!=='stick'&&angular)return [0,0]
    if(a.route==='split'){
      return axes.map(axis=>{
        const track=a.paths[axis],v=axis==='x'?x:y
        const amount=clamp(Math.abs(v)/(angular?track.full:1))
        const sign=track[axis==='x'?'reverseX':'reverseY']?-1:1
        const max=track.mode==='speed'?track.speed:track.limit
        return Math.sign(v)*sign*max*responseCurve.value(track.nodes,track.smooth,track.inverse,amount)
      })
    }
    if(a.route==='x')y=0
    if(a.route==='y')x=0
    const size=Math.hypot(x,y)
    const amount=clamp(size/(angular?p.full:1))
    const scale=size?responseCurve.value(p.nodes,p.smooth,p.inverse,amount)*(p.mode==='speed'?p.speed:p.limit)/size:0
    return [x*scale*(p.reverseX?-1:1),y*scale*(p.reverseY?-1:1)]
  }
  // One sample on the native yaw/pitch manifold. See aim_matched_imu.h.
  function matchImu(a,h,v,pitch){
    const yaw=a.reverseH?-h:h
    const tilt=a.reverseV?-v:v
    const rad=Math.PI/180, dt=1/1000
    if(a.space==='local_yaw'||a.space==='local_roll'){
      return a.space==='local_yaw'?[tilt,yaw,0]:[tilt,0,yaw]
    }
    let lateral=yaw,half=0
    for(let i=0;i<5;i++){
      const angle=Math.hypot(tilt,lateral)*dt*rad
      half=angle?Math.atan2(tilt*dt*rad*Math.sin(angle/2)/angle,Math.cos(angle/2)):0
      lateral=yaw/Math.min(1,Math.cos(half)*(a.space==='player'?1.41:1))
    }
    const middle=pitch*rad+half
    return [tilt,lateral*Math.cos(middle),-lateral*Math.sin(middle)]
  }
  function setup(b,type){
    const name=escapeText(partLabel(b.dataset.id))
    detail.classList.add('depthFocus','gyroFocus','buttonFocus','analogFocus')
    detail.setAttribute('aria-label','输出 · '+partLabel(b.dataset.id))
    detail.innerHTML=`<div class="gyroDesk">
      <button id="bind"></button>
      <div class="gyroActions"><span>${name}</span><button id="back">返回　Esc</button></div>
      <section class="buttonRig analogRig" aria-label="${kinds[type]}调参">
        <div class="keyScope">
          <div class="keyReadout"><h3></h3><output></output></div>
          <svg class="aoPlot" viewBox="0 0 630 360" role="img"></svg>
          <div class="keyFoot"></div>
        </div>
        <div class="aoParams"></div>
      </section>
    </div><button id="press" aria-label="拖动测试 ${name}"></button>`
  }

  function connect(b,type,press,exit,fitKey){
    const id=b.dataset.id
    const get=q=>detail.querySelector(q)
    const panel=get('.aoParams'),plot=get('.aoPlot'),link=get('#bind'),foot=get('.keyFoot')
    const {detachFocus}=positionFocus(b,press,232,fitKey)
    const detachDismiss=dismissOnBlank(detail,()=>exit())
    press.classList.toggle('mouseHit',type==='mouse')
    const mouse=type==='mouse',imu=type==='imu',trigger=type==='trigger',stick=type==='stick'
    const hardware=mouse||imu||stick
    const scope=imu?createImuScope(plot,panel,paint):null
    const spatial=()=>a.space==='world'||a.space==='player'
    panel.classList.toggle('aoHardware',hardware)
    let a,p,selected,drag,source,editing,testing=false
    let extent=200,test=[0,0],mouseTrial,trialOrigin,raw=[45,-30,90,0,0,1],pitch=30
    const format=n=>String(round(n))
    const curve=()=>!imu&&['continuous','speed'].includes(p.mode)
    const displacement=()=>mouse&&p.mode==='angle'
    const unit=()=>mouse?(p.mode==='speed'?'count/s':'count'):'%'
    const split=()=>a.route==='split'
    const pair=()=>a.route==='xy'||split()
    const owner=input=>imu?a:split()?a.paths[input.closest('[data-track]').dataset.track]:p
    const flagOwner=key=>imu?a:split()?a.paths[key==='reverseX'?'x':'y']:p
    const ranges=[20,50,100,200,500,1000,2000,5000,10000,20000,32000]
    const minRange=()=>ranges.find(n=>n>=Math.max(Math.abs(p.x),Math.abs(p.y)))??32000
    const radius=()=>mouse?Math.max(extent,minRange()):100
    const arrowLabel=()=>pair()?['水平','垂直']:[a.route==='y'?'垂直':'水平']
    const command=(key,label,flag=null,disabled=false)=>'<button type="button" data-ao="'+key+'"'+
      (flag===null?'':' aria-pressed="'+flag+'"')+(disabled?' disabled':'')+'>'+label+'</button>'
    const choice=(field,items,val)=>'<div class="'+(field==='mode'?'aoBank':'aoRoutes')+'" role="group" aria-label="'+(field==='mode'?'输出模式':'输出轴')+'">'+
      Object.entries(items).map(([k,v])=>command(field+'-'+k,instrumentGlyph(k)+v,k===val)).join('')+'</div>'
    const field=portSlider
    const note=t=>'<p>'+t+'</p>'
    function saveParams(){
      rememberSettings('out',id,{...settingsFor('out',id,editing),analogOutput:a},editing)
      save()
    }
    function setMode(resetSource=true){
      selected=p.nodes?.length?0:-1
      if(stick&&resetSource)source=active().in.includes(gyroId)&&gyroMode(current)!=='姿态'?'gyro':'axis'
      test=imu?[.6,.2]:[0,0]
      drag=null
    }
    function renderPanel(){
      scope?.stop()
      const mode=imu?a.imuMode:p.mode
      const group=imu?['raw','match']:mouse?['speed','fixed','angle']:['continuous','fixed']
      if(mouse)press.setAttribute('aria-label',mode==='fixed'?'按住测试单次位移':'拖动测试鼠标移动')
      let html=''
      html+=choice('mode',Object.fromEntries(group.map(k=>[k,modes[k]])),mode)
      if((stick||mouse)&&curve())html+=choice('route',routes,a.route)
      if(mouse&&mode==='angle')html+=choice('route',routes,viewRoute(p))
      if(imu){
        if(mode==='raw'){
          html+='<div class="aoMonitor"></div>'+note('原始六轴直接送往虚拟手柄。拖动读数条可单独测试各轴，输入端请选择「穿透」。')
        }else{
          html+='<div class="aoSpaces" role="group" aria-label="输出空间">'+Object.entries(spaces).map(([k,v])=>command('space-'+k,v,k===a.space)).join('')+'</div>'
          html+='<div class="aoFlags">'+command('reverseH','<span>水平反向</span>',a.reverseH)+command('reverseV','<span>垂直反向</span>',a.reverseV)+'</div>'
          html+=note('拖动左侧陀螺仪测试转向，白线表示输出方向。')
        }
      }else if(mode==='fixed'){
        const bound=mouse?32000:100
        html+=field('x',trigger?'扳机行程':arrowLabel()[0]+'偏移',trigger?0:-bound,bound,unit())
        if(pair())html+=field('y','垂直偏移',-bound,bound,unit())
        if(mouse){
          html+='<div class="aoRange"><span>坐标范围</span><div>'+command('zoom-in','−')+
            '<output></output>'+command('zoom-out','＋')+'</div></div>'
        }else{
          const steps=trigger?['25%','50%','75%','100%']:pair()?['↑','←','回中','→','↓']:['−100%','−50%','回中','50%','100%']
          html+='<div class="aoPresets">'+steps.map((label,i)=>command('step-'+i,label)).join('')+'</div>'
        }
        html+=note(mouse?'按键每触发一次，鼠标移动指定距离。向右、向下为正。':trigger?'触发时保持指定行程，松开后归零。':
          '触发时保持偏移，松开后回中。'+(pair()?'向右、向下为正。':a.route==='x'?'向右为正。':'向下为正。'))
      }else{
        if(mouse&&split()){
          html+=axes.map(k=>field('speed',k.toUpperCase()+' 最高速度',0,30000,'count/s',k)).join('')
        }else if(mouse){
          if(mode==='angle'){
            html+=field('counts','游戏 360°',1,200000,'count')
            const multiplier=(key,title)=>{
              const step=Number.isInteger(gain(p,key)*10) ? .1 : .01
              return field(key,title,step,10,'×',null,step)
            }
            html+=viewRoute(p)==='split'?multiplier('scaleX','X 轴倍率')+multiplier('scaleY','Y 轴倍率'):multiplier('scale','视角倍率')
          }else html+=field('speed','最高速度',1,30000,'count/s')
        }else if(split()){
          html+='<div class="aoAdjust aoSplit">'
          for(const [k,text,min,max,suffix] of [['limit','最大偏移',0,100,'%'],['full','游戏最大速度',1,3000,'°/s']]){
            html+='<div class="aoPair" role="group" aria-label="'+text+'"><div class="aoPairTitle">'+text+
              (k==='full'?'<span>仅陀螺仪输入</span>':'')+'</div>'
            for(const axis of axes)html+=field(k,axis.toUpperCase()+' '+text,min,max,suffix,axis)
            html+='</div>'
          }
          html+='</div>'
        }else{
          html+=field('limit',trigger?'最大行程':'最大偏移',1,100,'%')
          if(stick)html+=field('full','游戏最大速度',1,3000,'°/s')
        }
        if(!trigger&&mode!=='angle'){
          html+='<div class="aoFlags">'+arrowLabel().map((label,i)=>{
            const k=i||a.route==='y'?'reverseY':'reverseX'
            return command(k,label+'反向',flagOwner(k)[k])
          }).join('')+'</div>'
        }
        const tools=curve()?'<div class="aoTools">'+command('smooth','自动平滑',p.smooth)+command('linear','回归线性')+command('invert','反转曲线',null,!responseCurve.increasing(p.nodes))+'</div>':''
        html+=tools
        if(mouse&&mode==='speed'){
          html+=note('摇杆和轴按推量变速。陀螺仪请用「视角移动」。')
        }else if(mouse&&mode==='angle'){
          html+='<div class="aoFlags"><button class="followTurn" role="switch" data-ao="followTurn" aria-checked="'+p.angleFlags.followTurn+'" aria-describedby="turnHelp">持续跟转</button></div>'+
            '<dl id="turnHelp" class="turnHelp">'+
            '<dt>陀螺仪</dt><dd>按转动角度和游戏 360° Count 移动</dd>'+
            '<dt>触摸板</dt><dd>1× 时，滑过一个参考跨度转 360°</dd>'+
            '<dt>Flick</dt><dd>摇杆绑定「视角移动」，推杆即转向</dd>'+
            '<dt>Flick Stick</dt><dd>开启「持续跟转」，沿圈转动可继续转向</dd></dl>'
        }else if(!split()&&mode!=='speed')html+=note(stick?'游戏最大速度仅用于陀螺仪输入。':
          trigger?'左侧试压查看输出行程，拖动曲线可调整中段响应。':
          '正负方向共用同一条响应曲线。')
      }
      panel.innerHTML=html
      const fields=panel.querySelectorAll('.poseParam')
      if(hardware){
        analogControls.mount(panel,type,mode,changeField)
        if(imu&&mode==='raw')scope.meters(raw)
      }else if(fields.length&&mode!=='fixed'){
        const row=document.createElement('div')
        row.className='aoDials'
        fields[0].before(row)
        for(const f of fields){
          row.append(f)
          mountFocusDial(f,changeField)
        }
      }
      const heading=get('.keyReadout h3')
      heading.textContent=imu?(mode==='raw'?'六轴穿透':spaces[a.space]+'空间'):
        curve()?'响应曲线':displacement()?'鼠标位移':trigger?'固定行程':'固定偏移'
      get('.aoLegend')?.remove()
      if(split())heading.insertAdjacentHTML('afterend','<div class="aoLegend" role="group" aria-label="编辑响应曲线">'+
        axes.map(axis=>command('edit-'+axis,axis.toUpperCase()+' 轴',a.editAxis===axis)).join('')+'</div>')
      if(mouse&&curve()){
        if(split())get('.aoLegend').title='点击图例编辑对应轴，速度为 0 时该轴无输出。'
        else get('.motionField').title='满行程对应最高速度。'
      }
      foot.innerHTML=curve()?'<span class="aoNode"></span><label>输入 <input aria-label="节点输入百分比" data-coord="x" type="number" min="1" max="99" step="0.1">%</label><label>响应 <input aria-label="节点响应百分比" data-coord="y" type="number" min="0" max="100" step="0.1">%</label><div>'+command('remove','−')+command('add','＋')+'</div>'+
        (stick?'<div class="aoSource">'+command('axis','行程',source==='axis')+command('gyro','角速度',source==='gyro')+'</div>':''):
        '<span>'+(imu?imuHelp():displacement()?'拖动粉色落点或左侧鼠标预览位移':mouse?'拖动落点设置偏移 · 按左侧鼠标试用':'拖动粉色方块设置输出，按左侧控件试用')+'</span>'+
        (imu&&mode==='raw'?command('zero','静止'):mouse&&mode==='fixed'?command('center','偏移归零'):'')
      if(displacement()){
        foot.insertAdjacentHTML('beforeend',command('zero-motion','位移归零'))
        if(get('[data-field=counts]'))get('[data-field=counts]').title='填入游戏中转一圈所需的计数。'
      }
      if(mouse&&mode==='fixed'){
        get('[data-ao=zoom-in]').title='缩小坐标范围'
        get('[data-ao=zoom-out]').title='扩大坐标范围'
      }
      paint()
    }

    // A common plot coordinate system keeps drag hit areas independent of DPI.
    const line=(x,y,u,v,c='grid',d='')=>`<path class="${c}" d="M${x} ${y}L${u} ${v}" ${d}/>`
    const label=(x,y,t,anchor='middle',cls='')=>`<text x="${x}" y="${y}" class="${cls}" text-anchor="${anchor}">${t}</text>`
    const handle=(x,y,key,selected=true)=>`<g transform="translate(${x} ${y})" data-point="${key}">
      ${scopeArt.grip(selected)}<rect x="-20" y="-20" width="40" height="40" fill="transparent"/></g>`
    const X=x=>76+x*520,Y=y=>312-y*280
    function grid(xmax,ymax,deg=false,percent=false){
      let svg=''
      for(let i=0;i<=4;i++){
        const v=i/4
        svg+=line(X(v),Y(0),X(v),Y(1))+line(X(0),Y(v),X(1),Y(v))
        const speedUnit=split()&&!percent&&i===4?' °/s':''
        svg+=label(X(v),340,format(xmax*v)+(deg?'°':percent?'%':speedUnit))+
          label(60,Y(v)+5,format(ymax*v)+(split()&&!mouse?'%':''),'end')
      }
      return svg
    }
    const speedSample=()=>stick&&source==='gyro'
    const sampleAmplitude=()=>speedSample()?(split()?Math.max(a.paths.x.full,a.paths.y.full):360):1
    // Both traces use the same physical scale. Editing still uses local 0..1 nodes.
    function curveScale(track){
      const full=speedSample()?(split()?Math.max(a.paths.x.full,a.paths.y.full):track.full):100
      const limit=split()?(mouse?Math.max(1,a.paths.x.speed,a.paths.y.speed):100):mouse?track.speed:track.limit
      const sx=speedSample()?track.full/full:1,sy=split()?(mouse?track.speed:track.limit)/limit:1
      return {full,limit,sx,sy,px:t=>X(sx*t),py:t=>Y(sy*t)}
    }
    function traceCurve(track,scale,cls){
      const {px,py}=scale
      const points=[[X(0),Y(0)]]
      for(const {a:start,b:end,c,d} of responseCurve.segments(track.nodes,track.smooth,track.inverse)){
        if(c){
          const n=Math.ceil(Math.max(520*Math.abs(end.x-start.x),280*Math.abs(end.y-start.y))/2)
          for(let i=1;i<n;i++){
            const at=k=>responseCurve.cubic(start[k],c[k],d[k],end[k],i/n)
            points.push([px(at('x')),py(at('y'))])
          }
        }
        points.push([px(end.x),py(end.y)])
      }
      if(scale.sx<1)points.push([X(1),py(1)])
      return scopeArt.trace(points,cls)
    }
    function drawCurve(){
      const angular=speedSample(),amplitude=sampleAmplitude()
      const scale=curveScale(p),{px,py,full,limit}=scale
      const input=(split()?Math.abs(test[a.editAxis==='x'?0:1]):Math.min(1,Math.hypot(...test)))*amplitude
      const x=Math.min(1,input/(angular?p.full:1))
      const y=responseCurve.value(p.nodes,p.smooth,p.inverse,x)
      const out=project(a,p,test[0]*amplitude,test[1]*amplitude,angular)
      let svg=grid(full,limit,false,!angular)
      if(split()){
        const other=a.paths[a.editAxis==='x'?'y':'x']
        svg+=traceCurve(other,curveScale(other),'reference')
      }else svg+=line(X(0),Y(0),X(1),Y(1),'guide')
      svg+=traceCurve(p,scale,'response')+
        line(px(x),py(0),px(x),py(y),'guide')+line(px(0),py(y),px(x),py(y),'guide')+
        p.nodes.map((n,i)=>handle(px(n.x),py(n.y),i,i===selected)).join('')
      const marker=(u,v)=>'<rect width="12" height="12" fill="var(--marker)" x="'+(u-6)+'" y="'+(v-6)+'"/>'
      if(testing)svg+=split()?test.map((v,i)=>marker(X(clamp(Math.abs(v)*amplitude/(angular?full:1))),Y(Math.abs(out[i])/limit))).join(''):marker(px(x),py(y))
      const node=p.nodes[selected]
      get('.aoNode').textContent=node?'节点 '+(selected+1):'点击图中添加节点'
      for(const input of foot.querySelectorAll('input')){
        input.parentElement.hidden=!node
        if(node&&input!==document.activeElement)input.value=round(node[input.dataset.coord]*100)
      }
      get('[data-ao=remove]').disabled=!node
      get('[data-ao=add]').disabled=p.nodes.length>=8
      const reverse=get('[data-ao=invert]')
      reverse.disabled=!responseCurve.increasing(p.nodes)
      reverse.title=reverse.disabled?'节点输出须严格递增，才能交换横纵轴':'交换曲线的横纵轴'
      if(split())return [svg,mouse?'X '+format(out[0])+'　Y '+format(out[1])+' count/s':'X '+format(out[0])+'%　Y '+format(out[1])+'%']
      return [svg,(angular?format(input)+' °/s':format(input*100)+'%')+' → '+(testing&&pair()?'X '+format(out[0])+'　Y '+format(out[1]):format(out[a.route==='y'?1:0]))+(mouse?' count/s':'%')]
    }
    // The two axes share a scale, fixed while the point is being dragged.
    const plane={x:315,y:180,cell:36,steps:4}
    function moveTrial(dx,dy,fromMouse=false){
      const {cell,steps}=plane
      // Dragging the plot places the output point. A mouse trial applies both gains.
      const gains=viewGains(p),counts=p.counts
      mouseTrial.offset=[dx,dy].map((v,i)=>{
        const cells=clamp(v/cell*(fromMouse?gains[i]:1),-steps,steps)
        return (Math.abs(v)<1.5?0:cells)*mouseTrial.step/(counts*gains[i])
      })
    }
    function drawDisplacement(){
      const {x:cx,y:cy,cell,steps}=plane
      const [sx,sy]=viewCounts(p,360,360)
      const [x,y]=mouseTrial.offset.map((v,i)=>v*(i?sy:sx))
      if(sx!==mouseTrial.sx||sy!==mouseTrial.sy){
        const needed=Math.max(Math.abs(x)/steps,Math.abs(y)/steps,sx/20,sy/20)
        if(!mouseTrial.step||needed>mouseTrial.step||needed<mouseTrial.step/4){
          const base=10**Math.floor(Math.log10(needed))
          mouseTrial.step=[1,2,5,10].find(n=>n*base>=needed)*base
        }
        mouseTrial.sx=sx
        mouseTrial.sy=sy
      }
      const step=mouseTrial.step,px=cx+x*cell/step,py=cy+y*cell/step
      const reach=steps*cell,cap=steps*step
      const limit=cap>=10000?format(cap/1000)+'k':format(cap)
      let svg=line(cx-reach,cy,cx+reach,cy,'tick')+line(cx,cy-reach,cx,cy+reach,'tick')
      for(let i=-steps*4;i<=steps*4;i++){
        if(!i)continue
        const d=i*cell/4,major=i%4===0,r=major?6:3,tone=major?'tick':'grid'
        svg+=line(cx+d,cy-r,cx+d,cy+r,tone)+line(cx-r,cy+d,cx+r,cy+d,tone)
      }
      svg+=label(cx-reach-18,cy+5,'−'+limit,'end')+label(cx+reach+18,cy+5,'+'+limit,'start')+
        label(cx,cy-reach-17,'−'+limit)+label(cx,cy+reach+26,'+'+limit)+
        label(cx+reach+18,cy-16,'X','start','white')+label(cx+16,cy+reach+5,'Y','start','white')+
        scopeArt.trace([[cx,cy],[px,py]])+
        '<rect x="'+(cx-3)+'" y="'+(cy-3)+'" width="6" height="6" fill="var(--face)"/>'+handle(px,py,'motion')
      return [svg,'X '+format(x)+'　Y '+format(y)+' count']
    }
    function drawFixed(){
      const cap=drag?.cap||radius()
      if(!pair()){
        const start=trigger?0:-100,x=56+518*(p.x-start)/(100-start)
        let svg=line(56,177,574,177,'rail')+line(trigger?56:315,177,x,177,'response')
        for(let i=0;i<=20;i++){
          const at=56+518*i/20
          svg+=line(at,199,at,i%5?205:214,'tick')
          if(!(i%5))svg+=label(at,239,(start+(100-start)*i/20)+'%')
        }
        svg+=handle(x,177,'vector')+label(x,132,p.x+'%','middle','focus')
        return [svg,(testing?'输出 ':'设定 ')+p.x+'%']
      }
      const x=315+p.x*151/cap,y=177+p.y*151/cap
      let svg=''
      for(let i=-4;i<=4;i++){
        const d=i*151/4
        svg+=line(315+d,26,315+d,328)+line(164,177+d,466,177+d)
      }
      if(stick)svg+=scopeArt.ring(315,177,151,151,'edge')
      svg+=line(146,177,484,177,'tick')+line(315,16,315,337,'tick')+
        label(132,182,'−'+cap,'end')+label(498,182,'+'+cap,'start')+
        label(315,14,'上')+label(315,356,'下')+scopeArt.trace([[315,177],[x,y]])+handle(x,y,'vector')
      if(mouse){
        get('.aoRange output').textContent='±'+cap
        get('[data-ao=zoom-in]').disabled=cap<=minRange()
        get('[data-ao=zoom-out]').disabled=cap>=32000
        if(testing)svg+='<g class="mouseSample" style="--dx:'+(x-315)+'px;--dy:'+(y-177)+'px"><rect x="310" y="172" width="10" height="10" fill="var(--marker)"/></g>'
      }
      if(testing)svg+=scopeArt.ring(x,y,16,16,'tested')
      return [svg,(testing?'输出　':'')+'X '+p.x+'　Y '+p.y+' '+unit()]
    }
    function imuHelp(){
      if(a.imuMode==='match'&&!spatial())return '点击水平轴或垂直轴反转对应方向'
      return (a.imuMode==='raw'?'双矢量独立缩放':'点击 H / V 轴反向')+'　·　右键旋转　·　滚轮缩放　·　0 复位'
    }
    function drawImu(){
      if(a.imuMode==='raw'){
        const gyro=Math.hypot(...raw.slice(0,3)).toFixed(1),accel=Math.hypot(...raw.slice(3)).toFixed(2)
        return [scope.rawData(raw),'■ 角速度 '+gyro+' °/s　■ 加速度 '+accel+' g']
      }
      const [h,v]=test.map(n=>n*180)
      const w=matchImu(a,h,v,pitch)
      let svg=''
      if(spatial())svg=scope.spatial(a,w,pitch,label)
      else{
        scope.local()
        const axis=a.space==='local_yaw'?1:2
        const xOut=202+w[axis]*140/180,yOut=180-w[0]*140/180
        svg+=scope.axis('H',a.reverseH,[162,0],label(a.reverseH?39:365,204,'水平 → '+(a.reverseH?'−':'')+'XYZ'[axis],a.reverseH?'start':'end'))+
          scope.axis('V',a.reverseV,[0,-162],label(217,a.reverseV?346:24,'垂直 → '+(a.reverseV?'−':'')+'X','start'))+
          scopeArt.trace([[202,180],[xOut,yOut]],'imuVector')+
          '<rect class="imuVector" x="'+(xOut-4)+'" y="'+(yOut-4)+'" width="8" height="8"/>'
      }
      svg='<g class="imuProjection">'+svg+'</g>'
      svg+=label(423,59,'虚拟角速度  °/s','start','white')
      for(let i=0;i<3;i++){
        const top=102+i*54
        svg+=label(423,top,'XYZ'[i],'start')+label(601,top,format(w[i]),'end','white')+
          line(423,top+12,601,top+12,'rail')+line(512,top+12,512+89*clampUnit(w[i]/180),top+12,'response')
      }
      if(spatial())svg+=label(423,277,'测试俯仰  '+pitch+'°','start')+line(423,309,601,309,'rail')+handle(512+89*pitch/90,309,'pitch',false)
      return [svg,'H '+format(h)+'　V '+format(v)+' °/s']
    }
    function fieldReading(input,k){
      if(gainFields.includes(k))return gainText(gain(p,k))
      return owner(input)[k]
    }
    function paint(){
      for(const input of panel.querySelectorAll('.poseParam input:not(.motionRail)')){
        const k=input.closest('[data-field]').dataset.field
        if(input!==document.activeElement||input.type==='range')input.value=fieldReading(input,k)
      }
      for(const rail of panel.querySelectorAll('.motionRail'))rail.sync(curve()?null:radius())
      for(const dial of panel.querySelectorAll('.focusDial canvas'))dial.paint()
      const [picture,reading]=imu?drawImu():curve()?drawCurve():displacement()?drawDisplacement():drawFixed()
      plot.innerHTML=picture
      plot.setAttribute('aria-label',get('.keyReadout h3').textContent+' '+reading)
      const output=get('.keyReadout output')
      if(imu&&a.imuMode==='raw'){
        const [gyro,accel]=reading.split('　')
        const first=document.createElement('span')
        first.textContent=gyro
        output.replaceChildren(first,'　'+accel)
      }else output.textContent=reading
    }

    function setVector(x,y){
      if(!mouse&&pair()&&Math.hypot(x,y)>100){
        const s=100/Math.hypot(x,y)
        x=Math.trunc(x*s);y=Math.trunc(y*s)
      }
      p.x=Math.round(x);p.y=Math.round(y)
    }
    function editAxis(axis){
      if(!split()||a.editAxis===axis)return
      a.editAxis=axis
      p=path(a)
      selected=p.nodes.length?0:-1
      for(const key of axes)get('[data-ao=edit-'+key+']').ariaPressed=String(axis===key)
      get('[data-ao=smooth]').ariaPressed=String(p.smooth)
    }
    function changeField(input){
      const k=input.closest('[data-field]').dataset.field
      const value=clamp(input.valueAsNumber,+input.min,+input.max)
      const v=gainFields.includes(k)?Math.round(Math.round(value/input.step)*input.step*100):Math.round(value)
      if(Number.isFinite(v)){
        if(split())editAxis(input.closest('[data-track]').dataset.track)
        if(k==='x'||k==='y'){
          p[k]=v
          if(mouse&&input.closest('.motionField'))extent=radius()
          if(!mouse&&pair()){
            const other=k==='x'?'y':'x',max=Math.floor(Math.sqrt(10000-v*v))
            p[other]=clamp(p[other],-max,max)
          }
        }
        else owner(input)[k]=v
        saveParams()
      }
      input.value=fieldReading(input,k)
      paint()
    }
    panel.oninput=e=>{if(e.target.type==='range')changeField(e.target)}
    panel.onchange=e=>{if(e.target.type==='number')changeField(e.target)}
    panel.onkeydown=e=>{if(e.key==='Enter'&&e.target.type==='number')e.target.blur()}
    foot.onkeydown=panel.onkeydown
    foot.onchange=e=>{
      const k=e.target.dataset.coord,n=p.nodes[selected]
      if(!n||!k)return
      const v=round(e.target.valueAsNumber)/100
      if(Number.isFinite(v)){
        n[k]=k==='y'?clamp(v):clamp(v,(p.nodes[selected-1]?.x||0)+.001,(p.nodes[selected+1]?.x||1)-.001)
        if(!responseCurve.increasing(p.nodes))p.inverse=false
        saveParams()
      }
      e.target.value=round(n[k]*100)
      paint()
    }
    function add(x,y){
      if(p.nodes.length>=8)return
      if(x==null){
        const xs=[0,...p.nodes.map(n=>n.x),1]
        const spans=xs.slice(1).map((v,i)=>v-xs[i])
        const i=spans.indexOf(Math.max(...spans))
        x=(xs[i]+xs[i+1])/2
        y=responseCurve.value(p.nodes,p.smooth,p.inverse,x)
      }
      if(x<.01||x>.99||p.nodes.some(n=>Math.abs(n.x-x)<.01))return
      selected=p.nodes.findIndex(n=>n.x>x)
      if(selected===-1)selected=p.nodes.length
      p.nodes.splice(selected,0,{x,y});p.inverse=false
    }
    function operate(e){
      const key=e.target.closest('[data-ao]')?.dataset.ao
      if(!key)return
      const [name,value]=key.split('-')
      if(key==='zero-motion'){
        mouseTrial.offset=[0,0]
        paint();return
      }else if(name==='followTurn'){
        p.angleFlags.followTurn=!p.angleFlags.followTurn
        get('.followTurn').ariaChecked=String(p.angleFlags.followTurn)
        saveParams();return
      }else if(name==='edit'){
        editAxis(value)
        saveParams();paint();return
      }else if(name==='route'){
        if(mouse&&p.mode==='angle'){
          if(viewRoute(p)===value)return
          setViewRoute(p,value)
          saveParams();renderPanel();return
        }
        if(!(stick||mouse)||!curve()||a.route===value)return
        p=motionPath(a,p.mode,value)
        setMode(false)
      }
      else if(name==='mode'){
        if(imu)a.imuMode=value
        else if(stick||mouse){
          if(p.mode===value)return
          p=motionPath(a,value)
        }
        else p.mode=value
        setMode(!stick)
      }else if(name==='step'){
        if(trigger)setVector((+value+1)*25,0)
        else if(pair())setVector(...[[0,-100],[-100,0],[0,0],[100,0],[0,100]][value])
        else setVector((+value-2)*50,0)
        saveParams();paint();return
      }else if(name==='space'){
        if(a.space===value)return
        a.space=value
        for(const btn of panel.querySelectorAll('.aoSpaces button'))btn.ariaPressed=String(btn.dataset.ao===key)
        analogControls.syncSpace(panel)
        foot.querySelector('span').textContent=imuHelp()
        get('.keyReadout h3').textContent=spaces[value]+'空间'
        saveParams();scope.transition(paint);return
      }
      else if(name==='linear'){p.nodes=[{x:.5,y:.5}];p.inverse=p.smooth=false;selected=0}
      else if(name==='smooth'){p.smooth=!p.smooth;p.inverse=false}
      else if(name==='invert'){
        p.nodes=p.nodes.map(responseCurve.swap)
        p.inverse=!p.inverse
      }else if(name==='remove'){
        p.nodes.splice(selected,1);selected=Math.min(selected,p.nodes.length-1);p.inverse=false
      }else if(name==='add')add()
      else if(name==='axis'||name==='gyro'){source=name;renderPanel();return}
      else if(name==='zero'){raw.splice(0,6,0,0,0,0,0,1);paint();return}
      else if(name==='zoom'){
        extent=ranges[ranges.indexOf(radius())+(value==='in'?-1:1)]??radius()
        paint();return
      }
      else if(name==='center'){setVector(0,0);extent=200;saveParams();paint();return}
      else if(name.startsWith('reverse')){
        scope?.stop()
        if(split())editAxis(name==='reverseX'?'x':'y')
        const target=flagOwner(name)
        target[name]=!target[name]
        get('[data-ao='+name+']').ariaPressed=String(target[name])
        saveParams();paint();return
      }
      saveParams();renderPanel()
    }
    panel.onclick=foot.onclick=operate
    get('.keyReadout').onclick=operate
    function position(e){
      const point=new DOMPoint(e.clientX,e.clientY).matrixTransform(plot.getScreenCTM().inverse())
      return [point.x,point.y]
    }
    function adjust(e){
      if(!drag||!plot.hasPointerCapture(e.pointerId))return
      const [px,py]=position(e),key=drag.key
      const x=px-(drag.dx||0),y=py-(drag.dy||0)
      if(imu){
        if(key==='orbit'){scope.rotate(drag.start,x,y);paint();return}
        if(a.imuMode==='raw'){scope.simulate(raw,key,x,y);paint();return}
        if(key==='pitch')pitch=Math.round(90*clampUnit((x-512)/89))
        return paint()
      }else if(curve()){
        const n=p.nodes[selected]
        if(!n)return
        const {sx,sy}=curveScale(p)
        n.x=clamp(round((x-76)/520/sx),(p.nodes[selected-1]?.x||0)+.001,(p.nodes[selected+1]?.x||1)-.001)
        if(sy)n.y=clamp(round((312-y)/280/sy))
        if(!responseCurve.increasing(p.nodes))p.inverse=false
      }else if(displacement()){
        moveTrial(x-plane.x,y-plane.y)
      }else if(pair()){
        setVector(clampUnit((x-315)/151)*drag.cap,clampUnit((y-177)/151)*drag.cap)
      }else p.x=Math.round(clamp((x-56)/518)*(trigger?100:200)-(trigger?0:100))
      if(key!=='motion')drag.dirty=true
      paint()
    }
    plot.onpointerdown=e=>{
      if(!e.isPrimary||drag)return
      scope?.stop()
      const [x,y]=position(e)
      if(imu&&e.button===2&&(a.imuMode==='raw'||spatial())){
        e.preventDefault()
        drag={key:'orbit',start:scope.camera(x,y)}
        plot.setPointerCapture(e.pointerId)
        return
      }
      if(e.button)return
      let key=e.target.closest('[data-point]')?.dataset.point
      if(curve()){
        if(key!=null)selected=+key
        else{
          const before=p.nodes.length
          const {sx,sy}=curveScale(p)
          if(!sy)return
          add(round((x-76)/520/sx),clamp(round((312-y)/280/sy)))
          if(p.nodes.length===before)return
          saveParams()
        }
      }else if(displacement()){
        if(key!=='motion'&&Math.max(Math.abs(x-plane.x),Math.abs(y-plane.y))>plane.cell*plane.steps)return
        key='motion'
      }else if(imu){
        if(a.imuMode==='raw')key=key||'omega'
        else if(!key){
          if(!spatial()||x<404||y<280)return
          key='pitch'
        }
      }
      drag={key:key||'free',cap:radius()}
      // Preserve the grab point on the enlarged hit target, including after orbit.
      const grip=e.target.closest('g[data-point]')
      if(grip&&(imu||key==='motion'||mouse&&key==='vector')){
        const matrix=grip.transform.baseVal.getItem(0).matrix
        drag.dx=x-matrix.e;drag.dy=y-matrix.f
      }
      plot.setPointerCapture(e.pointerId)
      if(e.target.closest('[data-point]'))paint()
      else adjust(e)
    }
    plot.onpointermove=adjust
    plot.onlostpointercapture=()=>{
      if(drag?.dirty)saveParams()
      if(mouse&&p.mode==='fixed'&&drag)extent=drag.cap
      drag=null;paint()
    }

    function release(){
      if(!testing)return
      testing=false;trialOrigin=null
      if(curve())test=[0,0]
      delete b.dataset.manual
      if(trigger)setTravel(b,0)
      else if(!mouse)pose(b,0,0,false)
      paint()
    }
    function simulate(e){
      if(!testing||!press.hasPointerCapture(e.pointerId))return
      if(trialOrigin){
        const [x,y]=position(e)
        moveTrial(x-trialOrigin[0],y-trialOrigin[1],true)
        paint();return
      }
      const r=press.getBoundingClientRect()
      let x=clampUnit((e.clientX-r.left)/r.width*2-1),y=clampUnit((e.clientY-r.top)/r.height*2-1)
      if(trigger)x=clamp((y+1)/2)
      if(a.route==='x')y=0
      if(a.route==='y')x=0
      const length=Math.max(1,Math.hypot(x,y))
      if(curve()){x/=length;y/=length}
      test=[x,y]
      if(imu){
        if(a.imuMode==='raw')raw.splice(0,6,round(y*180),round(x*180),0,round(x),round(y),round(Math.sqrt(Math.max(0,1-x*x-y*y))))
        pose(b,x,y,true)
      }else if(!mouse){
        const amp=sampleAmplitude()
        const [ox,oy]=project(a,p,x*amp,y*amp,speedSample())
        if(trigger)setTravel(b,ox/100)
        else pose(b,ox/100,oy/100,true)
      }
      paint()
    }
    press.onpointerdown=e=>{
      if(e.button||!e.isPrimary)return
      scope?.stop()
      if(displacement())trialOrigin=position(e)
      b.dataset.manual='1';testing=true;press.setPointerCapture(e.pointerId);simulate(e)
    }
    press.onpointermove=e=>{if(!mouse||p.mode!=='fixed')simulate(e)}
    press.onlostpointercapture=release
    window.addEventListener('blur',release)
    setupStrip()
    press.onwheel=link.onwheel=e=>{if(!e.buttons&&!e.ctrlKey&&!e.metaKey)wheel.onwheel(e)}
    get('#back').onclick=()=>exit()
    link.onclick=()=>{saveParams();bind('out',id)}
    detail.refreshAction=()=>{
      release()
      if(drag?.dirty)saveParams()
      editing=current
      if(mouse){extent=200;mouseTrial={offset:[.25,-.125]}}
      a=settingsFor('out',id).analogOutput||defaults(type)
      if(!imu){
        // Sparse SDK presets need the defaults of their own output only.
        a.type=type
        a.route??=defaults(type).route
        a.paths??={}
        for(const [lane,saved] of Object.entries(a.paths))
          a.paths[lane]={...newPath(type),...saved}
      }
      if(mouse){
        const xy=path(a,'xy')
        if(xy.verticalPercent!=null)setViewRoute(xy,viewRoute(xy))
        xy.angleFlags={followTurn:xy.angleFlags?.followTurn??true}
      }
      if(stick)loadStick(a)
      // Old gains are ignored. Only retire them from this behavior on its next save.
      if(imu){
        delete a.verticalPercent
        delete a.horizontal
        delete a.vertical
      }
      p=imu?a:path(a)
      setMode()
      const bound=active().out.includes(id)
      link.ariaPressed=String(bound)
      link.textContent=(bound?'解除绑定':'绑定到')+'「'+db.names[current]+'」'
      link.title=link.textContent
      refreshKeys(equipment,'out')
      renderPanel();drawStrip()
    }
    detail.onclose=()=>{
      scope?.dispose()
      release()
      if(drag?.dirty)saveParams()
      window.removeEventListener('blur',release)
      detachDismiss();detachFocus()
      delete detail.refreshAction
      detail.classList.remove('depthFocus','gyroFocus','buttonFocus','analogFocus')
      detail.replaceChildren()
    }
    detail.refreshAction()
    detail.focus({preventScroll:true})
  }
  return {kind,setup,connect,describe,project,projectDirection,matchImu,defaultBinding}
})()
