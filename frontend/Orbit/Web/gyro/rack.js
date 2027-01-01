// The rig owns processing, graph interaction, calibration and serialization.
// This view owns composition and input feedback. It never copies a profile.
const rack = (() => {
  const host = document.createElement('div')
  host.id = 'motion-focus'
  const root = host.attachShadow({mode:'open'})
  root.innerHTML = '<link rel="stylesheet" href="rack.css"><link rel="stylesheet" href="acceleration.css"><link rel="stylesheet" href="reference.css" media="not all"><link rel="stylesheet" href="../fi-panels.css"><div class="surface"></div>'
  const q = s => root.querySelector(s)
  const surface = q('.surface')
  const src = s => document.querySelector('#gyro-page '+s)
  let sources = [], meters = [], currentPanel, moving, editing
  let tools = '', page = 'range'
  const text = value => esc(String(value)).replaceAll('"','&quot;')
  const on = bool => ' aria-pressed="'+!!bool+'"'
  const ico = path => '<svg aria-hidden="true" viewBox="0 0 16 16"><path fill-rule="evenodd" d="'+path+'"/></svg>'
  const pulse = ico('M0 7h3V3h2V1h2v5h1v4h1v3h1V7h2V5h2v2h2v2h-4v3h-1v3H8v-3H7V9H6V5H5v4H0z')
  function action(name, run, active, css='', disabled=false, content=''){
    const key=sources.push(run)-1
    return '<button type="button" class="'+css+'" data-op="'+key+'" aria-label="'+text(name)+'"'+(disabled?' disabled':'')+(active==null?'':on(active))+'>'+(content||text(name))+'</button>'
  }
  function flip(label, key, locked=false) {
    const val=!!readRig(key)
    return action(label,()=>change(key,!val),val,'switch',locked,'<i></i>'+label)
  }
  function change(key,v) {
    checkpoint()
    writeRig(key,v)
    renderGyro()
  }
  const stagePath=k=>'stages.'+rigState().selected+'.'+k
  const vector = (label,keys,values,selected,pick,buttons) => '<div class="keys" role="group" aria-label="'+label+'">'+keys.map((key,i)=>action(key,()=>pick(values[i]),selected===values[i],'',buttons?.[i]?.disabled)).join('')+'</div>'
  function chain() {
    const stages=[['raw','原始六轴'],['space','三维处理'],['project','模式与投影'],['flat','二维处理']]
    const stagesHtml=stages.map(([key,name])=>{
      const el=src('[data-stage="'+key+'"]'), sw=src('[data-stage-toggle="'+key+'"]')
      const selected=el.ariaPressed==='true'
      const choose=()=>el.click()
      return '<div class="stage">'+action(name,choose,selected,'',el.disabled,(el.querySelector('svg')?.outerHTML||'')+name)
        +(sw?action(name+'开关',()=>sw.click(),sw.ariaPressed==='true','bypass',sw.disabled,'<i></i>'):'')+'</div>'
    }).join('')
    const row=depthView?'<div class="process">'+stagesHtml+'</div>':stagesHtml
    return '<nav class="chain" aria-label="处理阶段">'+row+'</nav>'
  }
  function tabs(){
    return '<div class="bank" role="group" aria-label="处理参数">'+['dead','reduction','accel','filter'].map((k,i)=>{
      const el=src('[data-focus="'+k+'"]'),label=['死区','缩减','加速','滤波'][i]
      return action(label,()=>el.click(),rigState().focus===k,'',el.disabled,(el.querySelector('svg')?.outerHTML||'')+label)
    }).join('')+'</div>'
  }
  function meter(key,label,unit,low,high,step,digits,read=()=>readRig(key),write=v=>writeRig(key,v)){
    return meters.push({key,label,unit,low,high,step,digits,read,write})-1
  }
  function field(id) {
    const m=meters[id]
    return '<label class="lcd"><input inputmode="decimal" type="number" step="'+m.step+'" aria-label="'+m.label+'数值" data-field="'+id+'"><span>'+m.unit+'</span></label>'
  }
  function dial(id) {
    return '<button class="knob" type="button" role="slider" aria-label="'+meters[id].label+'" data-dial="'+id+'"><canvas width="56" height="56"></canvas></button>'
  }
  function dialGroup(id) {
    return '<div class="meter"><b>'+meters[id].label+'</b>'+dial(id)+field(id)+'</div>'
  }
  // Small diagrams show geometry, not decoration. The same detent can be
  // selected by click, wheel, arrow keys or dragging the selector.
  const models={
    球形:'M5 1h6v1h2v1h1v2h1v6h-1v2h-1v1h-2v1H5v-1H3v-1H2v-2H1V5h1V3h1V2h2z M5 3H4v1H3v2H2v1h3z M7 3v4h2V3z M11 3v4h3V6h-1V4h-1V3z M2 9v1h1v2h1v1h1V9z M7 9v4h2V9z M11 9v4h1v-1h1v-2h1V9z',
    椭球:'M4 3h8v1h2v1h1v1h1v4h-1v1h-1v1h-2v1H4v-1H2v-1H1v-1H0V6h1V5h1V4h2z M5 5H3v1H2v1h3z M7 5v2h2V5z M11 5v2h3V6h-1V5z M2 9v1h1v1h2V9z M7 9v2h2V9z M11 9v2h2v-1h1V9z',
    逐轴:'M2 6h4V2h8v8h-4v4H2z M4 8v4h4V8z M8 4v2h2v2h2V4z',
    圆形:'M5 1h6v1h2v1h1v2h1v6h-1v2h-1v1h-2v1H5v-1H3v-1H2v-2H1V5h1V3h1V2h2z M5 3v1H4v1H3v6h1v1h1v1h6v-1h1v-1h1V5h-1V4h-1V3z',
    椭圆:'M4 3h8v1h2v1h1v1h1v4h-1v1h-1v1h-2v1H4v-1H2v-1H1v-1H0V6h1V5h1V4h2z M4 5v1H2v4h2v1h8v-1h2V6h-2V5z'
  }
  function selector(name,names,val,select) {
    const id=meter('',name,'',0,names.length-1,1,0,()=>names.indexOf(val),i=>select(names[i]))
    meters[id].options=names
    return '<section class="tile picker"><div>'+dial(id)+'</div><div class="picks'+(name==='模式'?' modes':'')+'">'+names.map(n=>action(n,()=>select(n),n===val,'',false,(models[n]?ico(models[n]):'')+n)).join('')+'</div></section>'
  }
  function thresholds(r,m){
    const space=r.selected==='space',dead=r.focus==='dead',single=radial21(m)
    const shape=selector('形状',space?['球形','椭球','逐轴']:['圆形','椭圆','逐轴'],m.shape,n=>change(stagePath('shape'),n))
    const title=dead?'死区半径':'缩减终点'
    const keys=dead?['dead','y','z']:['end','endY','endZ']
    const ids=keys.slice(0,single?1:space?3:2).map((k,i)=>meter(stagePath(k),single?title:'XYZ'[i],'°/s',0,thresholdMax,.01,2))
    const hint=dead?'低于该速度时忽略输入。':'高于死区时生效，设为 0 关闭。'
    return shape+(single?'<section class="tile radius">'+dial(ids[0])+'<div><h3>'+title+'</h3>'+field(ids[0])+'<p>'+hint+'</p></div></section>':
      '<section class="tile"><h3>'+(dead?'分轴死区':'分轴缩减终点')+'</h3><div class="meters">'+ids.map(dialGroup).join('')+'</div></section>')
  }
  function projection(r){
    const names=[...document.querySelectorAll('.mode-choices51 button')]
    const top=selector('模式',names.map(x=>x.textContent),r.mode,n=>names.find(x=>x.textContent===n).click())
    const quat=r.mode==='四元数'
    if(!quat&&r.mode!=='简单')return top
    let out='<section class="tile route"><h3>'+(quat?'空间算法':'轴向分配')+'</h3>'
    if(quat) {
      const keys=[...document.querySelectorAll('.algorithm-keys49 button')]
      out+=vector('算法',keys.map(b=>b.textContent),[0,1,2],keys.findIndex(b=>b.ariaPressed==='true'),i=>keys[i].click())
    }
    for(const [i,row] of [...document.querySelectorAll('.route-row49')].entries()){
      const label=i?'垂直':'水平',axis=i?'vertical':'horizontal'
      const sign=axis+(quat?'QuatSign46':'Sign18')
      const source=quat?'<span>'+text(row.querySelector('.algorithm-source49 b').textContent)+'</span>':
        vector(label+'轴',['X','Y','Z'],[0,1,2],+r[axis+'Axis18'],v=>row.querySelectorAll('.source-keys49 button')[v].click(),row.querySelectorAll('.source-keys49 button'))
      out+='<div class="routeRow"><b>'+label+'</b>'+source+vector(label+'方向',['正向','反向'],['正向','反向'],r[sign]||'正向',v=>change(sign,v))+'</div>'
    }
    return top+out+'</section>'
  }
  function raw(){
    return ['角速度','加速度'].map((name,i)=>'<section class="tile raw"><h3>'+name+'<small>'+(i?'±4 g':'±2000 °/s')+'</small></h3>'+[...'XYZ'].map((a,j)=>'<div><b>'+a+'</b><span><i></i></span><output data-axis="'+(i*3+j)+'"></output></div>').join('')+'</section>').join('')
  }
  function filters(m){
    return '<div class="filters">'+['wdp','peak'].map((k,i)=>{
      const active=i?m.peak:m.filter,expanded=active&&m[k+'Advanced']
      const id=meter(stagePath(k+'Level'),'强度','%',0,100,.1,1)
      const details=motionFields.slice(i?10:0,i?15:10).map(([key,label,lo,hi,step,unit])=>{
        if(!expanded)return ''
        const index=meter(stagePath(k+'Values.'+key),label,unit,lo,hi,step,Math.max(2,String(step).split('.')[1]?.length||0))
        return '<div class="row"><span>'+label+'</span>'+field(index)+'</div>'
      }).join('')
      return '<section class="tile">'+flip(i?'PEAKSTOP':'WDP',stagePath(i?'peak':'filter'))+
        '<p>'+(i?'减速停枪识别':'自适应意图判断')+'</p><fieldset '+(active?'':'disabled')+'>'+dialGroup(id)+
        action('高级参数',()=>change(stagePath(k+'Advanced'),!expanded),expanded,'text',false,(expanded?'− ':'＋ ')+'高级参数')+'</fieldset></section>'+
        (expanded?'<section class="tile advanced"><h3>'+(i?'PEAKSTOP':'WDP')+' · 高级参数</h3><fieldset '+(active?'':'disabled')+'>'+details+'</fieldset></section>':'')
    }).join('')+'</div>'
  }
  function acceleration(m){
    const stage=rigState().selected
    const index=node47[stage]??-1, n=m.nodes13[index]
    const op=(name,content,after)=>{
      const b=src('.node-tools49 button[aria-label="'+name+'"]')
      return action(name,()=>{page=after;b.click()},null,'small',b.disabled,content)
    }
    const nav='<div class="row">'+flip('启用加速',stagePath('accel'))+vector('加速调节',['范围','节点'],['range','nodes'],page,x=>{page=x;mount()})+'</div>'
    let body=''
    if(page==='range'){
      const lo=meter(stagePath('accelMin'),'起始速度','°/s',0,()=>m.accelMax-1,1,2)
      const hi=meter(stagePath('accelMax'),'终止速度','°/s',()=>m.accelMin+1,2000,1,2)
      const gain0=meter(stagePath('startGain22'),'初始倍率','×',1,()=>m.gain,.01,3)
      const gain1=meter(stagePath('gain'),'最大倍率','×',()=>m.startGain22,16,.01,3)
      body='<section class="tile speeds"><div class="row"><div><b>起始速度</b>'+field(lo)+'</div><div><b>终止速度</b>'+field(hi)+'</div></div>'+
        '<div class="rail"><i></i>'+[lo,hi].map(id=>'<button class="grip" role="slider" aria-label="'+meters[id].label+'" data-slide="'+id+'"></button>').join('')+'</div><div class="row ticks"><span>0</span><span>500</span><span>1000</span><span>1500</span><span>2000</span></div></section>'+
        '<section class="tile gains">'+[gain0,gain1].map(id=>'<div>'+dial(id)+'<div><b>'+meters[id].label+'</b>'+field(id)+'</div></div>').join('')+'</section>'
    }else{
      const selected='<div class="row"><div class="nodes">'+[...src('.node-tabs49').children].map((b,i)=>action(b.textContent,()=>b.click(),i-1===index,'small')).join('')+'</div>'+op('添加节点','＋','nodes')+op('删除当前节点','−','nodes')+'</div>'
      const lim=i=>m.accelMin+i*(m.accelMax-m.accelMin)
      const speed=n?meter('','节点速度','°/s',()=>lim(m.nodes13[index-1]?.x||0),()=>lim(m.nodes13[index+1]?.x||1),.01,2,()=>lim(n.x),v=>updateNode21(index,'speed',v)):null
      const gain=n?meter('','节点倍率','×',()=>m.startGain22,()=>m.gain,.01,3,()=>m.startGain22+n.y*(m.gain-m.startGain22),v=>updateNode21(index,'gain',v)):null

      body='<section class="tile nodal">'+selected+'<div class="meters">'+(n?dialGroup(speed)+dialGroup(gain):'<p>起点使用初始倍率。添加节点后可拖动调节。</p>')+'</div></section>'
    }
    return nav+'<fieldset class="stack" '+(!m.accel?'disabled':'')+'>'+body+'<div class="row">'+flip('自动平滑',stagePath('smooth'))+action('反转曲线',gyroAccel.reverse,null,'text')+action('回归线性',()=>src('.reset49').click(),null,'text')+'</div></fieldset>'
  }
  function screen(){
    const telemetry=tools==='axes', monitoring=tools==='wave'
    const heading=depthView?'<span class="scopeMode" id="previewMode"></span>':'<header>'+pulse+'响应预览<span class="scopeMode" id="previewMode"></span></header>'
    return '<aside class="scope" aria-label="响应预览" aria-describedby="previewMode"><div class="display">'+heading+
      '<div class="plot"><slot name="plot"></slot></div><div class="lineHint"></div>'+
      '<div class="legend">'+(depthView?pulse:'')+'<i></i>处理前 <output></output><i></i>处理后 <output></output><small>°/s</small></div></div>'+
      '<div class="row tools"><span class="status"></span>'+['六轴读数','监看工具'].map((n,i)=>action(n,()=>{
        const next=i?'wave':'axes';tools=tools===next?'':next;mount()
      },i?monitoring:telemetry,'text',false,n+((i?monitoring:telemetry)?'  −':'  ＋'))).join('')+'</div>'+
      (telemetry?'<div class="tele"></div>':'')+
      '<div class="monitor" '+(monitoring?'':'hidden')+'><slot name="wave"></slot><div class="row"><select aria-label="模拟样本">'+src('#rig-scenario').innerHTML+'</select>'+
      action('回放样本',()=>src('#rig-play').click(),false,'play')+action('静止校准',()=>src('#rig-calibrate').click(),null,'calibrate')+'</div></div></aside>'
  }
  // Share the live rig's projected handles. Highlighting never writes a setting
  // or introduces another target over the draggable canvas.
  let readLink = null, linkEvents
  function coupleControls(body, plot) {
    linkEvents=new AbortController()
    const listen=(el,type,fn)=>el.addEventListener(type,fn,{signal:linkEvents.signal})
    const {selected,focus,stages}=rigState(), m=stages[selected]
    if(focus==='filter' && m){
      // Round only the idle display. Leave precision, step and saved values intact.
      for(const input of body.querySelectorAll('.advanced-fields25 input[type=number]')){
        const display=()=>{
          const v=input.valueAsNumber
          if(Number.isFinite(v))input.parentElement.dataset.idle=String(+v.toFixed(4))
          else delete input.parentElement.dataset.idle
        }
        display()
        listen(input,'input',display)
        listen(input,'blur',display)
      }
      return null
    }
    if(!m?.on || stageDisabled(selected))return null
    const mark=(nodes,active)=>nodes.forEach((el,i)=>{
      if(el.hasAttribute('data-linked')!==(i===active))el.toggleAttribute('data-linked',i===active)
    })
    if(focus==='dead'||focus==='reduction'){
      const dials=[...body.querySelectorAll((radial21(m)?'.master-section31':'.axes-section31')+' .knob-unit')]
      dials.forEach((el,i)=>{
        const show=()=>{if(!drag41)activeAxis41=i}
        const clear=()=>{if(!drag41&&activeAxis41===i)activeAxis41=-1}
        listen(el,'pointerenter',show)
        listen(el,'pointerleave',clear)
        listen(el,'focusin',show)
        listen(el,'focusout',clear)
      })
      return ()=>mark(dials,activeAxis41)
    }
    if(focus!=='accel'||!m.accel)return null
    const cursor=document.createElement('span')
    cursor.className='curve-cursor'
    cursor.hidden=true
    plot.append(cursor)
    const groups=['.value49','.wheel-cell49','.grip47','.node-tabs49 button','.node-knob49'].map(s=>[...body.querySelectorAll(s)])
    const [speeds,gains,grips,tabs,knobs]=groups
    const index=node47[selected]??-1
    let hot=-1,held=false
    const clear=()=>{if(!held)hot=-1}
    const channel=h=>h.id==='start'?0:h.id==='end'?1:h.index+2
    const watch=(el,k)=>{
      const show=()=>{hot=k}
      listen(el,'pointerenter',show)
      listen(el,'pointerleave',clear)
      listen(el,'focusin',show)
      listen(el,'focusout',clear)
    }
    for(const group of [speeds,gains,grips])group.forEach(watch)
    tabs.forEach((el,i)=>watch(el,i===0?0:i+1))
    knobs.forEach(el=>watch(el,index+2))
    const canvas=host.querySelector('#vector-scope')
    const point=e=>{
      if(held)return
      if(e.target.closest('.accel-legend')){hot=-1;return}
      const [x,y]=rigCanvasPoint(canvas,e)
      const hit=handles6.find(h=>h.kind==='curve'&&Math.hypot(x-h.x,y-h.y)<22)
      hot=hit?channel(hit):-1
    }
    // Keep the selected handle locked to the pointer throughout a drag.
    listen(plot,'pointerover',point)
    listen(plot,'pointermove',point)
    plot.onpointerdown=e=>{point(e);held=e.button===0&&hot!==-1}
    listen(plot,'pointerleave',clear)
    plot.onpointerup=plot.onpointercancel=plot.onlostpointercapture=()=>{held=false;clear()}
    let last=-1
    return ()=>{
      if(last!==hot){
        mark(speeds,hot);mark(gains,hot)
        mark(tabs,hot>1?hot-1:hot===0?0:-1)
        for(const el of knobs)el.toggleAttribute('data-linked',index>=0&&hot===index+2)
        last=hot
      }
      const handle=hot<0?null:handles6.find(h=>h.kind==='curve'&&channel(h)===hot)
      if(!handle||handle.x<0||handle.x>canvas.clientWidth||handle.y<0||handle.y>canvas.clientHeight){if(!cursor.hidden)cursor.hidden=true;return}
      const {x,y,plot:area,max,top}=handle
      const speed=max*(x-area.x)/area.w, gain=1+(top-1)*(1-(y-area.y)/area.h)
      const side=x>area.x+area.w/2?-1:1
      cursor.hidden=false
      cursor.dataset.side=side<0?'left':'right'
      cursor.style.left=Math.round(x+side*20)+'px'
      cursor.style.top=Math.round(y+(y<area.y+54 || (side>0&&y<area.y+area.h-50)?34:-48))+'px'
      setText(cursor,speed.toFixed(2)+' °/s · '+gain.toFixed(3)+'×')
    }
  }
  function mount(){
    const r=rigState(), stage=r.selected,m=r.stages[stage]
    const current=stage+(m?'/'+r.focus:'')
    const old=surface.querySelector('.params')
    const y=currentPanel===current?old?.scrollTop:0
    currentPanel=current
    sources=[];meters=[];editing=moving=null
    const lock=stageDisabled(stage)||r.mode==='关闭'
    const contents=depthView?'':m?({dead:()=>thresholds(r,m),reduction:()=>thresholds(r,m),accel:()=>acceleration(m),filter:()=>filters(m)})[r.focus]():stage==='raw'?raw():projection(r)
    surface.dataset.view=m?r.focus:stage
    const submenu=!depthView&&m?tabs():''
    let navigation
    if(depthView){
      navigation=chain()
    }else{
      const name=m?partName:stage==='raw'?'原始六轴':'模式与投影'
      navigation='<header><h2 title="'+text(name)+'">'+text(name)+'</h2>'+
        (m?flip(stage==='space'?'三维处理':'二维处理',stagePath('on'),lock):'')+'</header>'+submenu
    }
    surface.innerHTML='<section class="rack" aria-label="参数调节">'+navigation+
      '<div class="params"><fieldset class="stack" '+(m&&(!m.on||lock)?'disabled':'')+'>'+contents+'</fieldset></div>'+
      (lock?'<p>当前投影模式已跳过此阶段</p>':'')+'</section>'+screen()+(depthView?'':chain())
    // Keep the original physical controls in their own document. Only the
    // signal canvases move to slots; the rig still owns all input handlers.
    gravity(gravityHint())
    const main=document.querySelector('main')
    main.inert=!depthView
    main.classList.toggle('nativeTuning',depthView)
    if(depthView&&stage==='raw'){
      q('.legend').innerHTML=pulse+'<i></i>角速度 <output></output> °/s <i></i>加速度 <output></output> g'
    }
    if(!depthView && m && r.focus==='accel') gyroAccel.mount(q('.params .stack'),stage,lock||!m.on)
    const body=src('.controlbody9')
    linkEvents?.abort()
    if(m && r.focus==='accel' && gyroAccel.channel(r)>=0)
      mountAccelLegend(q('.plot'),host.querySelector('#vector-scope'),stage,m,lock||!m.on)
    readLink=depthView?coupleControls(body,q('.plot')):null
    if(depthView)body.querySelector('.customRack')?.attachPlot(q('.plot'))
    if(depthView)body.setAttribute('aria-label','调节参数')
    q('.params').scrollTop=y||0
    q('select').value=src('#rig-scenario').value
    q('select').onchange=e=>{const o=src('#rig-scenario');o.value=e.target.value;o.onchange()}
    const selected=q('.nodes button[aria-pressed=true]')
    if(selected)selected.parentElement.scrollLeft=selected.offsetLeft-selected.parentElement.clientWidth/2
    for(const [id,m] of meters.entries()){
      m.field=q('[data-field="'+id+'"]')
      m.knob=q('[data-dial="'+id+'"],[data-slide="'+id+'"]')
    }
    update()
    resizeRigCanvas()
  }
  const get=n=>typeof n==='function'?n():n
  function setText(el,value){if(el&&el.textContent!==value)el.textContent=value}
  function update(){
    if(!host.isConnected||!surface.firstChild)return
    for(const m of meters) {
      const v=+m.read(),low=get(m.low),high=get(m.high)
      if(!Number.isFinite(v))continue
      if(m.field&&m!==editing){
        const label=v.toFixed(m.digits)
        if(m.field.value!==label){
          m.field.value=label
          m.field.classList.toggle('long',label.length>=7)
        }
      }
      if(m.field){if(+m.field.min!==low||!m.field.min)m.field.min=low;if(+m.field.max!==high||!m.field.max)m.field.max=high}
      const knob=m.knob
      if(!knob||m===moving&&m.options||m.was===v&&low===m.lo&&high===m.hi)continue
      m.was=v;m.lo=low;m.hi=high
      knob.setAttribute('aria-valuenow',v)
      knob.setAttribute('aria-valuemin',low)
      knob.setAttribute('aria-valuemax',high)
      knob.setAttribute('aria-valuetext',m.options?.[v]??v.toFixed(m.digits)+m.unit)
      if(knob.dataset.slide!=null){
        const pct=v/20+'%'
        knob.style.left=pct
        knob.parentElement.style.setProperty(knob.dataset.slide==='0'?'--lo':'--hi',pct)
      }else paintDial(knob.firstChild,ratio(m,v),!!m.options)
    }
    readLink?.()
    const watch=q('.scope')
    if(watch.dataset.playing!==String(!!rigState().playing))watch.dataset.playing=!!rigState().playing
    const channel=gyroAccel.channel(rigState())
    const scripts=src('.customRack')
    scripts?.readPlot(instrumentPreview.monitors)
    setText(q('.scopeMode'),channel<0?src('#scope-space').textContent.split('/').at(-1).trim():'XYZ'[channel]+' 轴加速')
    setText(q('.lineHint'),gravityHint()||scripts?.plotHint||(channel>=0 && rigState().stages[rigState().selected].accel
      ? '点击图例或虚线切轴 · 拖动节点 · 滚轮缩放 · 0 复位'
      : src('.scope-bottom').textContent))
    setText(q('.status'),src('#calibration-state').textContent)
    const values=src('.trace-header').querySelectorAll('output')
    const raw=depthView&&surface.dataset.view==='raw'&&rigFrame
    const magnitude=raw&&[Math.hypot(...rigFrame.raw)*180,Math.hypot(...accel6())]
    q('.legend').querySelectorAll('output').forEach((n,i)=>setText(n,raw?magnitude[i].toFixed(2):values[i].value||'0.00'))
    const play=q('.play'),cal=q('.calibrate')
    const playing=!!rigState().playing
    if(play.ariaPressed!==String(playing))play.ariaPressed=String(playing)
    setText(play,src('#rig-play').textContent)
    setText(cal,src('#rig-calibrate').textContent)
    if(cal.disabled!==src('#rig-calibrate').disabled)cal.disabled=src('#rig-calibrate').disabled
    if(tools==='axes'){
      const rows=[...src('#readouts18').querySelectorAll('.tele-row18')]
      const tele=q('.tele')
      if(!tele.childElementCount)tele.innerHTML=rows.map(row=>'<div>'+[...row.children].map(()=>'<span></span>').join('')+'</div>').join('')
      rows.forEach((row,i)=>[...row.children].forEach((cell,j)=>setText(tele.children[i].children[j],cell.textContent)))
    }
    for(const el of root.querySelectorAll('[data-axis]')){
      const n=+el.dataset.axis,val=src('[data-six="'+n+'"]').textContent
      const perc=Math.max(-1,Math.min(1,parseFloat(val)/(n<3?2000:4)))*50
      const bar=el.previousElementSibling.firstChild
      bar.style.left=50+Math.min(0,perc)+'%'
      bar.style.width=Math.abs(perc)+'%'
      setText(el,val)
    }
  }

  const ratio=(m,v)=>m.options?v/(m.options.length-1):get(m.high)===2000&&!m.knob?.classList.contains('grip')?Math.log1p(v)/Math.log(2001):(v-get(m.low))/Math.max(.0001,get(m.high)-get(m.low))
  // Quantize the casing only. Values and drag coordinates are never quantized to the artwork.
  function paintDial(canvas,f,selector) {
    const ctx=canvas.getContext('2d'),c=getComputedStyle(host)
    const color=token=>c.getPropertyValue('--'+token).trim()
    const ink=color('ink'),light=color('face'),rose=color('signal'),shade=color('fi-bed')
    const sweep=selector?1.25:2.33,a=(2*f-1)*sweep
    ctx.clearRect(0,0,56,56)
    const count=selector?4:20
    for(let i=0;i<=count;i++){
      const r=(i/count*2-1)*sweep,w=i%5===0||selector?2:1
      ctx.fillStyle=i/count<=f?ink:shade
      ctx.fillRect(27+Math.round(26*Math.sin(r)),26-Math.round(26*Math.cos(r)),w,w)
    }
    for(let y=-26;y<=27;y++)for(let x=-27;x<=27;x++){
      const face=Math.hypot(x,y),back=Math.hypot(x,y-3)
      if(face>21&&back>21)continue
      let paint=ink
      if(face<19.4){
        paint=Math.hypot(x+.5,y+2.6)>19.7?'#cecbbf':light
        if(!selector&&face>16.2&&face<18.7&&Math.abs(Math.atan2(x,-y))<sweep&&Math.atan2(x,-y)<a)paint=rose
        const u=Math.abs(x*Math.cos(a)+y*Math.sin(a)),v=x*Math.sin(a)-y*Math.cos(a)
        if(selector){
          if(u<5.9&&Math.abs(v)<16)paint=ink
          if(u<4&&Math.abs(v)<14)paint=v>=7?rose:light
        }else{
          if(face>=14.2&&face<15.4)paint='#c3c0b5'
          if(u<1.9&&v>=2&&v<18.8)paint=ink
        }
      }
      ctx.fillStyle=paint;ctx.fillRect(x+27,y+26,1,1)
    }
  }
  function changeValue(m,v) {
    if(!Number.isFinite(v))return
    const result=Math.min(get(m.high),Math.max(get(m.low),+(Math.round(v/m.step)*m.step).toFixed(6)))
    if(result===m.read())return
    m.write(result)
    if(!m.options) {refreshRigLive();saveLab();update()}
  }
  root.addEventListener('click',e=>{
    const b=e.target.closest('[data-op]')
    if(b&&!b.matches(':disabled'))sources[b.dataset.op]()
  })
  const fieldOf=e=>meters[e.target.dataset.field]
  root.addEventListener('focusin',e=>{editing=fieldOf(e)||null})
  root.addEventListener('focusout',e=>{if(fieldOf(e)){editing=null;update()}})
  root.addEventListener('change',e=>{
    const m=fieldOf(e)
    if(m){checkpoint();changeValue(m,e.target.valueAsNumber);e.target.value=m.read().toFixed(m.digits)}
  })
  const getMeter=el=>meters[el.dataset.dial??el.dataset.slide]
  root.addEventListener('keydown',e=>{
    if(depthView&&navigateInstrumentStages(e,root))return
    if(e.target.matches('input,select')){
      e.stopPropagation()
      if(e.key==='Enter')e.target.blur()
      if(e.key==='Escape'){e.preventDefault();editing=null;update();e.target.blur()}
      return
    }
    const m=getMeter(e.target)
    if(!m||!['ArrowLeft','ArrowRight','ArrowUp','ArrowDown','Home','End'].includes(e.key))return
    e.preventDefault();checkpoint()
    changeValue(m,e.key==='Home'?get(m.low):e.key==='End'?get(m.high):+m.read()+(['ArrowUp','ArrowRight'].includes(e.key)?1:-1)*m.step)
  })
  root.addEventListener('wheel',e=>{
    const b=e.target.closest('[data-dial],[data-slide]')
    if(!b||b.matches(':disabled'))return
    const m=getMeter(b)
    e.preventDefault();e.stopPropagation();checkpoint()
    changeValue(m,+m.read()-Math.sign(e.deltaY)*m.step*(m.options||e.shiftKey||m.step>=1?1:10))
  },{passive:false})
  root.addEventListener('pointerdown',e=>{
    const b=e.target.closest('[data-dial],[data-slide]')
    if(!b||b.matches(':disabled')||e.button!==0)return
    e.preventDefault()
    root.activeElement?.blur()
    const m=getMeter(b), value=+m.read(), slide=b.dataset.slide!=null
    const range=b.parentElement.getBoundingClientRect().width
    const height=host.getBoundingClientRect().height/930
    let pending=value
    checkpoint();moving=m
    b.setPointerCapture(e.pointerId)
    b.onpointermove=ev=>{
      const dx=ev.clientX-e.clientX,dy=e.clientY-ev.clientY,fine=ev.shiftKey ? .1 : 1
      if(m.options){
        pending=Math.max(0,Math.min(m.options.length-1,Math.round(value+(dx+dy)/(32*height))))
        paintDial(b.firstChild,ratio(m,pending),true)
      }else if(slide)changeValue(m,value+fine*dx/range*2000)
      else{
        const t=(dy+dx*.45)*fine/height
        const v=get(m.high)===2000&&get(m.low)===0?
          Math.expm1(Math.log1p(value)+t*.027):value+t*(get(m.high)-get(m.low))/210
        changeValue(m,v)
      }
    }
    b.onlostpointercapture=()=>{
      b.onpointermove=null;moving=null
      if(m.options&&pending!==value)m.write(pending)
      else update()
    }
  })
  let savedFocus
  function release(){
    const focused=root.activeElement
    savedFocus=focused?.getAttribute('aria-label')
    host.replaceChildren()
    if(host.isConnected)host.remove()
    const old=document.querySelector('main')
    old.inert=false;old.style.visibility=''
  }
  function attach(){
    const old=document.querySelector('main')
    const chart=src('#vector-scope'),wave=src('#rig-wave')
    old.style.visibility='hidden';old.inert=true
    chart.slot='plot';wave.slot='wave'
    host.append(chart,wave)
    document.body.append(host)
    mount()
    if(savedFocus)q('[aria-label="'+CSS.escape(savedFocus)+'"]')?.focus({preventScroll:true})
    if(!host.dataset.started) {
      host.dataset.started='1'
      setTimeout(()=>host.setAttribute('settled',''),840)
      const observer=new ResizeObserver(()=>{if(host.isConnected)resizeRigCanvas()})
      observer.observe(q('.surface'))
      // A shadow root's styles can finish in any order. Do not reveal a
      // partially styled instrument or wait on the inactive reference layout.
      const styles=Array.from(root.querySelectorAll('link:not([media="not all"])'))
      Promise.all(styles.map(link=>link.sheet||new Promise(resolve=>{
        link.onload=link.onerror=resolve
      }))).then(()=>{
        resizeRigCanvas()
        host.style.visibility='visible'
        send('mounted')
      })
    }
  }
  function compare(){
    root.querySelector('link[href="../fi-panels.css"]').media=depthView?'all':'not all'
    root.querySelector('link[href="rack.css"]').media=depthView?'all':'not all'
    root.querySelector('link[href="reference.css"]').media=depthView?'not all':'all'
    mount()
  }
  function gravity(hint){
    const key=q('.modes [aria-label="四元数"]')
    if(key){key.classList.toggle('gravityWarning',!!hint);key.title=hint}
    const line=q('.lineHint')
    line?.classList.toggle('gravityWarning',!!hint)
    if(hint)setText(line,hint)
  }
  return {release,attach,update,compare,gravity}
})()
