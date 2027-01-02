const touchFocus=(()=>{
  const M=touchModel
  const {clamp,contains,overlap,title}=M
  const glyph={contact:'dead',click:'fixed',swipe:'split',stick:'xy',delta:'speed',position:'match',raw:'raw',zones:'split',fixed:'fixed',move:'xy'}
  const icon=k=>instrumentGlyph(glyph[k]||k)
  function setup(b){
    const name=escapeText(partLabel(b.dataset.id))
    detail.classList.add('depthFocus','gyroFocus','buttonFocus','analogFocus','touchFocus')
    detail.setAttribute('aria-label',(mode==='in'?'输入':'输出')+' · '+partLabel(b.dataset.id))
    detail.innerHTML=`<div class="gyroDesk">
      <button id="bind"></button>
      <div class="gyroActions"><span>坐标 · ${name}</span><button id="back">返回　Esc</button></div>
      <section class="buttonRig analogRig touchRig" aria-label="触摸板调参" tabindex="-1" autofocus>
        <div class="keyScope">
          <div class="keyReadout"><h3></h3><output></output><button class="keyPlay">演示</button></div>
          <div class="tpPlot"><svg viewBox="0 0 620 370" role="img" aria-label="触摸板预览"></svg></div>
          <div class="keyFoot"><span role="status"></span></div>
        </div>
        <section class="aoHardware tpPanel">
          <div class="aoBank"></div>
          <div class="tpBody"></div>
        </section>
      </section>
    </div><button id="press" aria-label="滑动测试触摸板"></button>`
    if(mode==='in'){
      const rig=detail.querySelector('.touchRig')
      rig.classList.add('inputTouch')
      const flow=document.createElement('nav')
      flow.className='tpFlow chain'
      flow.setAttribute('aria-label','触摸板信号流程')
      flow.innerHTML=Object.entries({raw:'原始触摸',zones:'区域映射'}).map(([k,label])=>
        '<div class="stage"><button data-cmd="tab" data-stage="'+k+'">'+icon(k)+label+'</button></div>').join('')
      rig.before(flow)
      rig.querySelector('.aoBank').remove()
      rig.querySelector('.keyFoot').insertAdjacentHTML('beforeend','<span class="tpWindow">最近 3 秒</span>')
      rig.querySelector('.keyScope').insertAdjacentHTML('beforeend','<section class="tpRail aoHardware"></section>')
    }
  }
  const menu=(key,label,entries,value='')=>'<select class="tpSelect" aria-label="'+label+'" data-menu="'+key+'">'+
    (value===''?'<option value="" hidden>'+label+'</option>':'')+
    Object.entries(entries).map(([k,v])=>'<option value="'+k+'" '+(k===value?'selected':'')+'>'+escapeText(v)+'</option>').join('')+'</select>'
  const btn=(k,label,extra='')=>'<button type="button" data-cmd="'+k+'" '+extra+'>'+label+'</button>'
  const toggle=(k,text,v)=>'<button class="outputSwitch" role="switch" data-toggle="'+k+'" aria-checked="'+!!v+'"><i></i>'+text+'</button>'
  function choices(k,label,items,v,style){
    const keys=Object.entries(items).map(([key,text])=>btn('set',text,
      'data-key="'+k+'" data-value="'+key+'" aria-pressed="'+(key===String(v))+'"'))
    return '<div class="'+style+'" role="group" aria-label="'+label+'">'+keys.join('')+'</div>'
  }
  const opts=(k,label,items,v,style='aoRoutes')=>'<div class="tpLine"><b>'+label+'</b>'+
    choices(k,label,items,v,style)+'</div>'
  const select=(k,label,entries,v)=>'<div class="tpLine"><b>'+label+'</b>'+menu(k,label,entries,String(v))+'</div>'
  const slider=(k,label,l=0,h=100,u='%')=>portSlider(k,label,l,h,u)
  const note=text=>'<p class="tpNote">'+text+'</p>'
  function connect(b,press,exit,fitKey){
    const id=b.dataset.id,input=mode==='in',q=s=>detail.querySelector(s)
    const {detachFocus}=positionFocus(b,press,input?161:226,fitKey)
    const dismiss=dismissOnBlank(detail,()=>exit())
    const plot=q('.tpPlot svg'),body=q('.tpBody'),bank=q('.aoBank'),link=q('#bind'),foot=q('.keyFoot span')
    const display=q('.keyReadout output'),play=q('.keyPlay')
    const rail=q('.tpRail'),flow=q('.tpFlow')
    const motion=stickMotion(plot,input?{isolate:touchRegionView.isolate}:{})
    const circle=b.dataset.surface==='circle',aspect=parseFloat(b.style.width)/parseFloat(b.style.height)||b.offsetWidth/b.offsetHeight
    const W=Math.min(552,310*aspect),H=W/aspect,X=(620-W)/2,Y=(370-H)/2
    const px=x=>X+x*W/100,py=y=>Y+y*H/100
    let surface=input?M.surface():null,editOwner=profile()
    const monitor=input?touchMonitor():null
    const hasMapping=input&&profile().bindings[current]?.in.includes(id)
    let stage=input?(surface.raw||hasMapping?'zones':'raw'):'fixed',z=surface?.zones[0],op=z&&M.ports(z)[0],out
    const editingRegions=()=>input&&stage==='zones'&&!surface.raw
    const passing=()=>input&&stage==='zones'&&surface.raw
    let drag,trial,frame,lastFrame,flash=0,reading='',message='',marks=[],trace=[],pressed=false,latched=false
    let live=false,points=new Map(),previous=null,waitingDelete='',lastAction
    let companion=null,priorPoint=null
    const tracks=new Map(),contactTracks=new Map(),hit=new Map(),edges=new Map(),events=new Map()
    const ignoredMarks=new Set()
    const candidates=input?conditionSources(id):[]
    let pendingType='',groupMode=false,editingRanges=false
    function refreshSlot(){
      if(z?.input.slots)op=M.ports(z).find(v=>v.id===op?.id)||M.ports(z)[0]
    }
    const bound=i=>!!profile().bindings[i]?.[mode].includes(id)
    const saved=i=>profile().params[paramKey(mode,id,i)]
    const owners=o=>db.names.map((_,i)=>i).filter(i=>bound(i)&&(o?saved(i)?.touchInput?.some(r=>r.op.id===o.id):saved(i)?.passTouch))
    const params=()=>!input?out:stage==='raw'?surface:z?.input.slots?z.input:op
    const partnerPoint=()=>companion&&companion.mode!=='raw'&&M.point(companion,companion.move==='relative'?[0,0]:[50,50])
    function previewPartner(){
      const footRow=foot.parentElement
      const last=footRow.querySelector('.tpPartner')?.value
      footRow.querySelector('.tpPartner')?.remove()
      companion=null
      if(input||!['move','fixed'].includes(stage))return
      const peers=db.names.flatMap((name,i)=>{
        const v=i!==current&&bound(i)&&saved(i)?.touchOutput
        return v&&['move','fixed','raw'].includes(v.mode)?[[i,name]]:[]
      })
      if(!peers.length)return
      const select=document.createElement('select')
      select.ariaLabel='模拟另一行为已触发'
      select.className='tpPartner'
      select.add(new Option('同时测试…',''))
      for(const [i,name] of peers)select.add(new Option(name,i))
      select.onchange=()=>{
        resetTrial()
        companion=select.value===''?null:saved(+select.value).touchOutput
        const name=select.selectedOptions[0].text
        if(!companion)setMessage('')
        else if(companion.mode==='raw')setMessage('「'+name+'」已穿透，暂停其他触点')
        else{
          const first=M.claim(companion.slot),slot=M.claim(out.slot,[first])
          setMessage(slot?'「'+name+'」占用 0'+first+' · 在左侧测试 0'+slot:'触点 0'+first+' 已占用，请选自动或另一触点')
        }
        draw()
      }
      footRow.append(select)
      if(last&&peers.some(([i])=>i===+last)){select.value=last;select.onchange()}
    }
    const setMessage=s=>{message=s;footer()}
    function persist(replacement){
      if(!input)rememberSettings(mode,id,{...settingsFor(mode,id),touchOutput:out})
      else {
        // Every affected behavior remembers only its own region and settings.
        for(let i=0;i<db.names.length;i++){
          const p=saved(i)
          if(!bound(i)||!p?.touchInput)continue
          const rows=[]
          for(const zone of surface.zones)for(const operation of M.ports(zone))
            if((zone===z&&replacement?.owner===i)||p.touchInput.some(r=>r.op.id===operation.id))
              rows.push(M.snapshot(zone,operation))
          if(!rows.length&&!p.passTouch){
            const set=profile().bindings[i]
            set.in=set.in.filter(k=>k!==id);set.clearedin=!set.in.length
            delete profile().params[paramKey(mode,id,i)]
          }else rememberSettings(mode,id,{...p,touchInput:rows,orientation:orientation(),touchMode:surface.raw?'raw':'zones'},i)
        }
      }
      save()
    }
    const orientation=()=>({flipX:surface.flipX,flipY:surface.flipY,angle:surface.angle})
    function separateDirections(){
      return !editingRanges&&op?.range&&M.vectorMode(z.input)==='eight'&&
        new Set(z.input.slots.map(v=>owners(v)[0])).size>1
    }
    function selectedBatch(){
      return op?.range?.batch&&(groupMode||!editingRanges&&M.vectorMode(z.input)==='eight')
        ?op.range.batch:null
    }
    function selection(){
      if(!editingRegions()||!op)return []
      const batch=selectedBatch()
      if(batch)return M.ports(z).filter(v=>v.range.batch===batch)
      return [op]
    }
    function bindSelected(){
      pendingType=''
      if(editingRegions()&&separateDirections()){openRanges(true);return}
      if(!input){
        persist();bind(mode,id);return
      }
      if(stage!=='zones')return
      const p=settingsFor(mode,id),raw=surface.raw
      const selected=selection()
      if(raw?owners(null).some(i=>i!==current):!selected.length||selected.some(v=>M.occupied(profile(),v.id,current)))return
      const rows=bound(current)?p.touchInput||[]:[]
      if(raw){
        p.passTouch=!(bound(current)&&p.passTouch)
      }else{
        const remove=selected.every(v=>rows.some(r=>r.op.id===v.id))
        for(const item of selected){
          const idx=rows.findIndex(r=>r.op.id===item.id)
          if(idx<0)rows.push(M.snapshot(z,item))
          else if(remove)rows.splice(idx,1)
        }
        if(!bound(current))p.passTouch=false
        surface.raw=false
      }
      p.touchInput=rows;p.orientation=orientation();p.touchMode=surface.raw?'raw':'zones'
      if(!p.passTouch&&!p.touchInput.length){
        if(bound(current))bind(mode,id)
        return
      }
      rememberSettings(mode,id,p)
      if(!bound(current))bind(mode,id)
      else{save();render()}
    }
    function updateLink(){
      link.hidden=input&&stage==='raw'
      if(link.hidden){refreshKeys($('#equipment'),mode);return}
      const selected=editingRegions()?op:null
      const targets=editingRegions()?selection():[null]
      const assigned=input?targets.length&&targets.every(v=>owners(v).includes(current)):bound(current)
      const missing=input&&selected?.trigger==='组合键'&&!selected.members.length
      const other=input?targets.flatMap(owners).find(i=>i!==current):undefined
      link.disabled=input&&(other!==undefined||editingRegions()&&(!op||missing&&!assigned))
      link.textContent=missing&&!assigned?'先选择组合成员':other!==undefined?'已绑定「'+db.names[other]+'」':link.disabled?'先选择区域':(assigned?'解除绑定':'绑定到')+'「'+db.names[current]+'」'
      link.ariaPressed=String(assigned)
      if(passing())link.textContent='穿透 · '+link.textContent
      if(selected&&separateDirections()){
        link.disabled=false
        link.textContent='选择要绑定的方向'
        link.ariaPressed='false'
      }else if(input&&selected&&!link.disabled){
        const label=targets.length>1&&selected.range?.batch?stickNames[selected.range.preset]:
          selected.type==='swipe'?title(selected):operationLabel(selected)
        link.textContent=label+' · '+link.textContent
      }
      link.title=input&&selected&&!link.disabled?link.textContent:(input?title(selected):M.outputs[stage])+' · '+link.textContent
      padDefaults.link(link)
      refreshKeys($('#equipment'),mode)
    }
    function regionHint(text){
      foot.classList.toggle('tpHint',!!text)
      setMessage(text)
    }
    function addZone(){
      const zones=surface.zones
      const center={x:30,y:30,w:40,h:40}
      const free=rect=>!zones.some(a=>overlap(a,rect))
      let next=free(center)?center:null
      for(const size of [40,25,10])for(let y=0;y<=100-size&&!next;y++)for(let x=0;x<=100-size&&!next;x++){
        const rect={x,y,w:size,h:size}
        if(circle&&Math.hypot(x+size/2-50,y+size/2-50)>49)continue
        if(free(rect))next=rect
      }
      if(!next&&surface.overlap){
        next=center
        for(let i=0;i<5&&zones.some(a=>a.x===next.x&&a.y===next.y&&a.w===next.w&&a.h===next.h);i++)
          next={...center,x:35+i*5,y:35+i*5}
      }
      if(!next)return regionHint('空位不足。请拖动角点缩小区域，或开启「允许重叠」。')
      pendingType='';groupMode=editingRanges=false;z={...M.zone(M.nextName(zones)),...next}
      zones.push(z)
      op=M.ports(z)[0]
      change()
    }
    function header(){
      if(input){
        for(const item of flow.querySelectorAll('[data-stage]'))item.ariaPressed=String(item.dataset.stage===stage)
      }else bank.innerHTML=Object.entries(M.outputs).map(([k,text])=>btn('tab',icon(k)+text,'data-stage="'+k+'" aria-pressed="'+(k===stage)+'"')).join('')
      q('.keyReadout h3').textContent=input?(stage==='raw'?'原始触摸':passing()?'原生穿透':'区域布局'):M.outputs[stage]
    }
    // Both the map and the list show only live bindings from this profile.
    const summaries=new Map(),regionTabs=new Map()
    const operationLabel=touchRegionView.label
    function indexBindings(){
      summaries.clear()
      const bySlot=new Map()
      for(const [i,row] of Object.entries(profile().bindings)){
        if(!row.in.includes(id))continue
        for(const item of saved(i)?.touchInput||[])bySlot.set(item.op.id,i)
      }
      for(const a of surface.zones){
        const items=M.ports(a).filter(o=>bySlot.has(o.id)).map(o=>({
          owner:bySlot.get(o.id),name:padDefaults.label(bySlot.get(o.id)),label:touchRegionView.label(o),id:o.id
        }))
        summaries.set(a,items)
      }
    }
    // The navigator and the inspector read the same current-profile index.
    // Moving between regions never collapses a list of unrelated controls.
    // Raw samples are always unmodified. Older profiles can still transform region coordinates.
    function priorOrientation(){
      const active=[surface.flipX&&'水平反向',surface.flipY&&'垂直反向',surface.angle&&'旋转 '+surface.angle+'°'].filter(Boolean)
      if(!active.length)return ''
      return btn('resetOrientation','校正中 · 复位','class="tpResetOrientation" title="'+escapeText(active.join(' · ')+'，点击恢复原始方向')+'"')
    }
    function regionRail(){
      const tabs=surface.zones.map(a=>touchRegionView.tab(a,summaries.get(a),a===z))
      rail.setAttribute('aria-label','区域列表')
      rail.innerHTML='<div class="tpAdd">'+toggle('raw','原生穿透',surface.raw)+
        '<div class="tpRegionTools">'+toggle('overlap','允许重叠',surface.overlap)+
        btn('addZone','＋ 添加区域','class="tpCommand"')+'</div></div>'+
        '<div class="tpRegionNav"><div class="tpList">'+(tabs.join('')||'<span>暂无区域</span>')+'</div>'+priorOrientation()+'</div>'
      regionTabs.clear()
      rail.querySelectorAll('.tpList button').forEach((el,i)=>regionTabs.set(surface.zones[i],el))
      for(const el of rail.querySelectorAll('.tpRegionTools,.tpList,.tpResetOrientation'))el.inert=surface.raw
      rail.querySelector('[aria-pressed=true]')?.scrollIntoView({block:'nearest',inline:'nearest'})
    }
    function bindingRow(label,row){
      const item=summaries.get(z).find(v=>v.id===row.id)
      return '<div class="tpLine tpBinding" data-row-id="'+row.id+'"><b>'+label+'</b>'+
        (item?'<strong title="'+escapeText(item.name)+'">'+escapeText(item.name)+'</strong>':'<span>未绑定</span>')+'</div>'
    }
    function buttonPanel(){
      const labels=buttonRows.map(k=>operationLabel(z.input.gestures[k]))
      let h='<div class="tpGestures" role="group" aria-label="触发方式与绑定的行为">'+
        '<div class="keyListTitle"><b>触发方式</b><span>绑定的行为</span></div>'+
        buttonChoices(labels)+'</div><div class="tpGestureParams">'
      if(op.trigger==='组合键')h+=chordControls(op)
      const timing=keyTiming[timingRows.indexOf(buttonRows.indexOf(op.trigger))]
      if(timing&&!(op.trigger==='组合键'&&op.order==='held'))h+=slider(...timing.slice(0,4),'ms')
      return h+opts('exclusive','触发时机',{false:'并行触发',true:'互斥触发'},op.exclusive,'aoRoutes fiIndicatorChoice')+
        note(operationLabel(z.input.gestures['按下'])+(op.exclusive?'会等待判定。其他手势成立时跳过。':'立即生效，也能同时触发其他手势。'))+'</div>'
    }
    function paintGestures(){
      for(const lane of body.querySelectorAll('.tpGestures .keyLane')){
        const row=z.input.gestures[buttonRows[lane.dataset.row]]
        const item=summaries.get(z).find(v=>v.id===row.id)
        const key=lane.querySelector('.laneName')
        key.dataset.cmd='locate'
        key.dataset.rowId=row.id
        key.setAttribute('aria-pressed',String(row.id===op.id))
        key.querySelector('span').textContent=item?.name??'未绑定'
        key.title=operationLabel(row)+' · '+(item?.name??'未绑定')
        lane.classList.toggle('assigned',!!item)
        lane.classList.toggle('editing',row.id===op.id)
      }
    }
    const {delta,...regionTypes}=M.types
    function regionPanel(){
      indexBindings()
      regionRail()
      if(!z)return '<div class="tpBlank">'+icon('zones')+'<h3>还没有触摸区域</h3>'+
        note('点击左侧「添加区域」，再选择区域类型。')+'</div>'
      const pencil='<svg viewBox="0 0 12 12" aria-hidden="true"><path d="M0 9h1V8h1V7h1V6h1V5h1V4h1V3h1v1h1v1h1v1H8v1H7v1H6v1H5v1H4v1H3v1H0zM8 2h1V1h2v1h1v2h-1v1h-1V4H9V3H8z"/></svg>'
      const name=btn('rename','<span>'+escapeText(z.name)+'</span>'+pencil,'aria-label="重命名区域" title="'+escapeText(z.name)+' · 改名"')
      let header='<div class="tpAreaHead"><div>'+name+'</div>'+btn('deleteZone','删除','aria-label="删除区域"')+
        menu('type','区域类型',regionTypes,M.isVector(z.input)?'stick':z.input.type)+'</div>'
      if(pendingType)header+='<div class="tpLine tpConfirm"><b>改为'+M.types[pendingType]+'会解除本区绑定</b>'+btn('acceptType','切换')+btn('cancelType','取消')+'</div>'
      return header+'<div class="tpSettings">'+(M.isButton(op)?buttonPanel():parameters(op))+'</div>'
    }
    function rawPanel(){
      monitor.mount(rail)
      return '<div class="tpLine tpReadoutHead"><h3>触点坐标</h3><span>左上角为原点</span></div>'+
        '<div class="tpContacts"></div>'
    }
    function channelList(){
      const slots=M.ports(z)
      const tile=v=>{
        const name=summaries.get(z).find(item=>item.id===v.id)?.name
        const selected=groupMode?v.range?.batch===op.range?.batch:v.id===op.id
        const text=operationLabel(v)
        const glyph=v.type==='swipe'?'<svg aria-hidden="true" viewBox="0 0 16 16" fill="currentColor"><path transform="rotate('+
          v.direction*45+' 8 8)" d="M7 1h2v2h2v2h2v2H9v8H7V7H3V5h2V3h2z"/></svg>':stickIcon(v.range.preset||stickRangeKind(v.range))
        return btn('locate','<span>'+glyph+text+'</span><b>'+escapeText(name??'未绑定')+'</b>',
          'data-row-id="'+v.id+'" aria-pressed="'+selected+'" title="'+escapeText(text+' · '+(name??'未绑定'))+'" class="tpPort '+(name==null?'':'bound')+'"')
      }
      const swipe=z.input.type==='swipe'
      if(swipe)slots.sort((a,b)=>a.direction-b.direction)
      const ways=swipe?' data-ways="'+slots.length+'"':''
      return '<div class="tpChannels"'+ways+'>'+slots.map(tile).join('')+'</div>'
    }
    const regionControls={note,slider,btn,toggle,choices,opts}
    function vectorPanel(o){
      const mode=M.vectorMode(z.input),items=summaries.get(z)
      const separate=separateDirections()
      const item=items.find(v=>v.id===o.id)
      const name=item?escapeText(item.name):'未映射'
      const value=separate?'分方向 · '+items.length+'/4':item?'<strong>'+name+'</strong>':'<span>未映射</span>'
      const summary='<div class="tpBinding" aria-label="映射的行为" data-row-id="'+o.id+'" title="'+
        (separate?'分方向绑定':name)+'">'+value+'</div>'
      return touchRegionView.vectorControls(o,mode,summary,regionControls,z)
    }
    function rangePanel(o){
      const r=o.range
      const choices={whole:'整体',sector:'自定义区域',four:'四向',eight:'八向'}
      if(z.input.slots.some(v=>v.range.kind==='whole'))delete choices.whole
      const add=menu('addRange','＋ 添加范围',choices)
      let h='<div class="tpLine tpRangeHead">'+btn('ranges','‹ 返回','class="tpVectorLink"')+
        '<b>范围设置</b>'+add+'</div>'+channelList()
      if(z.input.slots.length>1||r.kind!=='whole'){
        const group=r.batch?btn('group',groupMode?'单独调整':'选择'+stickNames[r.preset]+'整组','class="tpCommand"'):''
        h+='<div class="tpLine">'+group+btn('dropRange','删除'+(r.batch?'方向组':'当前范围'),'class="tpDrop"')+'</div>'
      }
      h+='<div class="radialControls">'+rangeEditor.panel()+'</div>'
      if(!groupMode&&r.kind==='sector')h+=slider('begin','起始角',0,359,'°')+slider('finish','终止角',1,360,'°')
      return h+note(r.batch?'选择整组可绑定同一个行为。点击某个方向可单独绑定或调整。':
        r.kind==='whole'?'拖动白色方块调激活范围，空心点调维持范围。':
        '拖动图中的白色方块调整角度。每个区域可以单独绑定行为。')
    }
    function positionPanel(o){
      return '<section class="tpPositionInfo">'+bindingRow('区域坐标',o)+
        note('这个区域就像一整块真实触摸板。<br>手指落在区域中心，输出坐标就是 (50%, 50%)。')+
        touchCoordinateRows()+'</section>'+
        touchRegionView.outsideControls(o,regionControls)
    }
    function parameters(o){
      if(M.isVector(o))return editingRanges?rangePanel(o):vectorPanel(o)
      if(o.type==='position')return positionPanel(o)
      if(o.type==='swipe'){
        let h=''
        h+=opts('ways','滑动方向',{4:instrumentGlyph('xy')+'四向',8:instrumentGlyph('eight')+'八向',
          ...(o.ways==='free'?{free:'任意方向'}:{})},o.ways,'tpMode')
        h+=o.ways==='free'?bindingRow('任意方向',o):channelList()
        h+='<div class="tpSwipePair">'+slider('distance','触发距离',1,100)+
          slider('swipeMs','触发时限',0,Math.max(2000,o.swipeMs),'ms')+'</div>'
        return h+'<div class="tpLine tpSwipeOptions">'+toggle('continuous','连续触发',o.continuous)+
          note('<span class="tpTimeHint"></span>')+'</div>'
      }
      return ''
    }
    function outputPanel(){
      const o=out
      if(stage==='raw')return '<h3>原生穿透</h3>'+note('保留输入触点及其移动、抬起和按压状态。请配合原始触摸使用。')
      if(stage==='click')return toggle('latch','切换保持',o.latch)+note(o.latch?'第一次触发按下，再次触发松开。':'随行为按下和松开。')+'<div class="tpRule"></div>'+toggle('repeat','连发',o.repeat)+(o.repeat?slider('hz','频率',1,20,'Hz'):'')
      let h=opts('slot','触点',{auto:'自动',one:'01',two:'02'},o.slot)
      if(stage==='move')h+=select('move','移动方式',{absolute:'绝对位置',relative:'相对移动',stick:'中心偏移'},o.move)
      if(stage==='fixed'||o.move!=='absolute'){
        h+='<div class="tpRule"></div><h3>'+(stage==='fixed'?'触点位置':o.move==='stick'?'中心位置':'起始位置')+'</h3>'+
          slider('x','水平位置')+slider('y','垂直位置')
        if(stage==='move'&&o.move==='stick')h+=slider('radius','移动半径',1,100)
        h+=btn('center','回到中心','class="tpCommand"')
      }
      return h+note(stage==='fixed'?'触发时接触指定位置，释放时抬起。':'行为开始时落指，结束时抬起。可拖动左侧触摸板测试。')
    }
    function controls(){
      refreshSlot()
      const r=op?.range
      const p=r?{...params(),dead:op.shape===false?0:op.dead,lo:r.lo,hi:r.hi,begin:regionStart(r),finish:regionEnd(r)}:params()
      const hint=q('.tpTimeHint')
      if(hint){
        const when=p.swipeMs?p.swipeMs+' ms 内':'不限时，'
        hint.textContent=when+'滑够 '+p.distance+'% 即触发。\n'+(p.continuous?'每次触发后重新计时、测距。':'每次落指只触发一次。')
      }
      for(const el of body.querySelectorAll('[data-field] input')){
        const k=el.closest('[data-field]').dataset.field
        if(el!==document.activeElement)el.value=p[k]
      }
      for(const dial of body.querySelectorAll('.focusDial canvas'))dial.paint()
    }
    let rangeHint=''
    function footer(){
      if(passing()){
        const owner=owners(null)[0]
        foot.textContent='区域映射已暂停 · '+(owner==null?'在左侧绑定原生穿透':'穿透已绑定「'+padDefaults.label(owner)+'」')
        return
      }
      if(!message&&input&&stage==='zones'&&op&&M.isButton(op)){
        foot.textContent=op.type==='click'?'按住 Ctrl 点击左侧触摸板试按 · 拖动区域或角点调整范围':'点击左侧触摸板试触 · 拖动区域或角点调整范围'
        return
      }
      if(!message&&input&&stage==='zones'&&op?.range){
        if(editingRanges)foot.textContent=rangeHint||
          (groupMode?'选中整组 · 点击一个方向可单独设置':op.range.kind==='sector'?'拖动白色方块调整角度':'可添加方向组或自定义区域')
        else if(op.type==='delta')foot.textContent='在左侧滑动试推 · 箭头越长，滑动越快'
        else foot.textContent=(M.landingZone(op)?'拖动白色方块调整起步范围 · ':'')+
          (op.reach==='edge'?'滑至区域边缘即推满':'拖动粉色方块调整推满距离')
        return
      }
      if(!message&&input&&stage==='zones'&&op?.type==='swipe'){
        const guide=M.swipeGuide(z,op,aspect)
        const track=tracks.get(z.id),live=track?.swipe
        foot.textContent=live?'已滑 '+Math.floor(live.distance)+'% / '+op.distance+'%　·　'+
          (trial?.demo?'演示用时 ':'用时 ')+Math.ceil(live.elapsed)+' ms'+(op.swipeMs?' / '+op.swipeMs+' ms':'')+
          (live.expired?'　·　超时，请抬指重试':''):
          guide.beyondPad?'虚线超出触摸板 · 拖回粉色方块可缩短距离':
          guide.beyondZone?'从区域内起滑 · 滑出区域后仍可触发':
          '白点为示例起点 · 拖动粉色方块调整距离'+(op.ways==='free'?'':'和方向')
        return
      }
      if(!message&&editingRegions()&&op?.type==='position'){
        foot.textContent='在左侧触摸板试滑 · 左上角为区域原点'
        return
      }
      foot.textContent=message||(input?(stage==='zones'?
        (z?(rangeKey()?'拖动角点调整区域 · 拖动粉色方块调范围':'拖动区域或角点 · 左侧试滑 · Ctrl 模拟按下'):surface.zones.length?'选择区域进行编辑':'点击「添加区域」开始划分'):
        '在左侧触摸板试滑 · 按住 Ctrl 试压'):
        stage==='raw'?'在左侧试滑或连接支持触摸的设备':stage==='click'?'按住左侧触摸板试压':
        stage==='move'&&out.move==='absolute'?'拖动屏幕中的触点测试坐标':'拖动屏幕中的触点调整位置')
    }
    function renderPanel(animate=false){
      message='';waitingDelete='';resetTrial()
      const scroll=body.scrollTop
      const previousSettings=q('.tpSettings')
      const settingsScroll=previousSettings&&previousSettings.dataset.region===z?.id&&!animate?previousSettings.scrollTop:0
      refreshSlot();header()
      if(rail){
        body.dataset.stage=rail.dataset.stage=stage
        q('.tpWindow').hidden=stage!=='raw'
        body.inert=passing()
        plot.inert=passing()
      }
      foot.classList.remove('tpHint')
      body.innerHTML=input?(stage==='raw'?rawPanel():regionPanel()):outputPanel()
      if(input&&stage==='zones'){
        paintGestures()
        const pair=body.querySelector('.tpSwipePair')
        if(pair){
          pair.querySelector('[data-field=distance]').title='100% 为整块触摸板的高度'
          pair.querySelector('[data-field=swipeMs]').title='时限设为 0 可取消限时'
          analogControls.verticalFader(pair.querySelector('[data-field=distance]'),[1,25,50,75,100])
          mountFocusDial(pair.querySelector('[data-field=swipeMs]'),setField,true)
        }
      }
      const radial=body.querySelector('.radialControls')
      if(radial){
        const controls=rangeEditor.mount(radial,()=>selection().map(v=>v.range),{
          preview(){motion.stop();refreshRangePlot()},commit:()=>persist(),slide:false,shiftStep:.1
        })
        radial.sync=controls.sync
        radial.finish=controls.finish
        rangeHint=radial.sync()
      }
      body.scrollTop=scroll
      const settings=q('.tpSettings')
      if(settings){
        settings.dataset.region=z.id
        settings.scrollTop=settingsScroll
        const port=settings.querySelector('.tpPort[aria-pressed=true]')
        if(port)port.parentElement.scrollTop=Math.max(0,port.offsetTop+port.offsetHeight-port.parentElement.clientHeight+5)
      }
      const chord=body.querySelector('.chordLine')
      if(chord&&!body.inert){
        const paint=chordMemberEditor(chord,candidates,next=>{
          if(!next.length&&owners(op).length){
            regionHint('已绑定的组合至少需要一个成员，请先添加新成员。')
            return
          }
          op.members=next
          paint(next)
          resetTrial();persist();regionHint('');updateLink();draw()
        })
        paint(op.members)
      }
      controls();footer();updateLink();previewPartner()
      if(animate&&input){
        const local=animate!=='flow'&&editingRegions()&&!!z
        const box=local?z:{x:0,y:0,w:100,h:100}
        motion.change(()=>{
          draw()
          const view=plot.viewBox.baseVal
          const fit=Math.min(620/view.width,370/view.height)
          const u=x=>(px(x)-view.x-view.width/2)*fit+310
          const v=y=>(py(y)-view.y-view.height/2)*fit+185
          const bounds=[v(box.y),620-u(box.x+box.w),370-v(box.y+box.h),u(box.x)]
          plot.parentElement.style.setProperty('--tp-clip','inset('+bounds.map(n=>n+'px').join(' ')+')')
        },local)
      }else if(animate)motion.change(draw)
      else {motion.stop();draw()}
    }
    function change(animate=false){
      persist()
      renderPanel(animate)
    }
    const shape=(x,y,w,h,attrs='')=>'<rect x="'+x+'" y="'+y+'" width="'+w+'" height="'+h+'" '+attrs+'/>'
    const dot=(u,v,r,cls)=>'<circle cx="'+px(u)+'" cy="'+py(v)+'" r="'+r+'" class="'+cls+'"/>'
    const line=(x,y,u,v,cls)=>'<path d="M'+x+' '+y+' L'+u+' '+v+'" class="'+cls+'"/>'
    const rangeKey=()=>input&&stage==="zones"&&op&&({delta:'guard',swipe:'distance',stick:op.reach==='edge'?'':'radius'})[op.type]
    function refreshRangePlot(){
      rangeHint=q('.radialControls').sync()
      footer()
      const list=q('.tpSettings .tpChannels')
      if(list){
        const offset=list.scrollTop
        list.outerHTML=channelList()
        q('.tpSettings .tpChannels').scrollTop=offset
      }
      updateLink();draw()
    }
    function rangePlot(cx,cy,radius,geometry){
      const x=px(cx),y=py(cy)
      const span=radius
      const dead=op.shape===false?0:op.dead??0
      const edge=op.type==='stick'&&op.reach==='edge'
      const neutral=edge?geometry.neutral*H/100:span*dead/100
      const limit=a=>edge?geometry.reach(...stickXY(a,1))*H/100:span
      const scale=(n,a)=>neutral+(limit(a)-neutral)*n/100
      // Include exact corner rays so edge mode follows the rectangle.
      function contour(a,w,n){
        if(!edge)return 'M'+stickXY(a,scale(n,a))+stickArc(a,w,scale(n,a))
        const cuts=[0,w]
        for(const u of [z.x,z.x+z.w])for(const v of [z.y,z.y+z.h]){
          const offset=stickTurn(Math.atan2((u-cx)*aspect,cy-v)*180/Math.PI-a)
          if(offset>0&&offset<w)cuts.push(offset)
        }
        if(n<100)for(let i=4;i<w;i+=4)cuts.push(i)
        return 'M'+cuts.sort((l,r)=>l-r).map(i=>stickXY(a+i,scale(n,a+i))).join('L')
      }
      let art='<defs><clipPath id="tpRangeClip">'+shape(px(z.x),py(z.y),W*z.w/100,H*z.h/100)+'</clipPath></defs>'+
        '<g clip-path="url(#tpRangeClip)"><g transform="translate('+x+' '+y+')" pointer-events="none">'
      for(const slot of selection()){
        const r=slot.range,a=r.start||0,w=r.width||360
        const area=(lo,hi)=>{
          const outer=contour(a,w,hi),inner=contour(a,w,lo)
          return w===360?outer+'Z'+inner+'Z':edge?
            outer+'L'+inner.slice(1).split('L').reverse().join('L')+'Z':
            stickArea(a,w,scale(lo,a),scale(hi,a))
        }
        if(r.holdBand){
          const active=tracks.get(z.id)?.activeBands?.has(slot.id)
          art+='<path class="holdOutline'+(active?' holding':'')+'" fill-rule="evenodd" d="'+area(...r.holdBand)+'"/>'
        }
        const d=area(r.lo,r.hi)
        art+='<path d="'+d+'" fill-rule="evenodd" fill="var(--signal)" fill-opacity=".14" stroke="var(--signal)" stroke-width="2"/>'
      }
      art+='</g>'
      if(editingRanges&&!marks.length&&span>0&&dead<100){
        // Place the two grips on opposite sides of the longer axis.
        // Narrow rings still need two independent pointer targets.
        const r=op.range,angle=r.kind==='sector'?r.start+r.width/2:z.w*W>=z.h*H?90:180
        const handle=(key,a,n)=>{
          const [dx,dy]=stickXY(a,scale(n,a))
          return '<g data-range="'+key+'" data-span="'+span+'" style="cursor:move">'+
            shape(x+dx-5,y+dy-5,10,10,'fill="var(--face)" stroke="var(--ink)" stroke-width="2"')+
            shape(x+dx-10,y+dy-10,20,20,'fill="transparent"')+'</g>'
        }
        const inner=r.kind==='sector'?angle:angle+180
        if(selection().every(v=>v.range.holdBand)){
          const gap=r.kind==='sector'?r.width*.23:22
          const rx=Math.max(0,z.w*W/200-10),ry=Math.max(0,z.h*H/200-10)
          const at=(a,n)=>stickXY(a,scale(n,a))
          const taken=[at(inner,r.lo),at(angle,r.hi)]
          for(const [key,ray,n] of [['holdHi',angle+gap,r.holdBand[1]],['holdLo',inner-gap,r.holdBand[0]]]){
            const [dx,dy]=at(ray,n)
            // A short region can clip a circular contour. Keep the grip
            // inside the glass and map the drag back to its true radius.
            const candidates=[[0,0],...[90,-90,180,0].map(turn=>stickXY(ray+turn,21))]
              .map(([u,v])=>[clamp(dx+u,-rx,rx),clamp(dy+v,-ry,ry)])
            const p=candidates.find(([u,v])=>taken.every(([i,j])=>Math.hypot(i-u,j-v)>17))||candidates[0]
            const offset=[p[0]-dx,p[1]-dy]
            taken.push(p)
            art+=rangeEditor.holdGrip([x+dx,y+dy],key,'data-range="'+key+'" data-span="'+span+'"',offset)
          }
        }
        art+=handle('lo',inner,r.lo)+handle('hi',angle,r.hi)
        if(!groupMode&&r.kind==='sector'){
          const mid=(r.lo+r.hi)/2
          art+=handle('finish',r.start,mid)+handle('begin',r.start+r.width,mid)
        }
      }
      return art+'</g>'
    }
    function swipePlot(){
      const guide=M.swipeGuide(z,op,aspect)
      const track=tracks.get(z.id)
      const start=(!track?.reenter&&track?.start)||drag?.origin||guide.start
      const ports=M.ports(z)
      return touchRegionView.swipe({
        box:[px(z.x),py(z.y),W*z.w/100,H*z.h/100],
        origin:[px(start[0]),py(start[1])],direction:guide.direction,
        distance:op.distance,height:H,free:op.ways==='free',idle:!marks.length,
        ports:ports.map(p=>({id:p.id,direction:p.direction,bound:owners(p).length>0})),
        hot:hit.get(op.id)>performance.now()
      })
    }
    function draw(){
      const regions=editingRegions()
      let captions='',velocity='',originLabel=''
      const area=circle?dot(50,50,W/2,'tpDisc'):shape(X,Y,W,H)
      let art='<defs><clipPath id="touchBounds">'+area+'</clipPath></defs><g clip-path="url(#touchBounds)">'+
        '<g class="tpGlass">'+area+'</g>'
      for(let i=1;i<10;i++){
        art+=line(px(10*i),Y,px(10*i),Y+H,i===5?'tpCenter':'grid')+line(X,py(10*i),X+W,py(10*i),i===5?'tpCenter':'grid')
      }
      if(regions){
        // Draw smaller regions last so they remain selectable inside larger ones.
        const layers=[...surface.zones].sort((a,b)=>b.w*b.h-a.w*a.h||Number(a===z)-Number(b===z))
        for(const a of layers){
          const sel=z===a,x=px(a.x),y=py(a.y),w=a.w*W/100,h=a.h*H/100
          const hot=M.ports(a).some(o=>hit.get(o.id)>performance.now())
          const inside=a.input.type==='swipe'||M.restricted(a.input)?tracks.has(a.id):marks.some(pt=>contains(a,pt))
          regionTabs.get(a)?.classList.toggle('inside',inside)
          art+='<g data-area="'+a.id+'" class="tpZone '+(sel?'active':'')+(inside?' inside':'')+(hot?' triggered':'')+'">'+shape(x,y,w,h)+'</g>'
        }
        captions=touchRegionView.captions(layers,z,op,summaries,px,py,!marks.length&&!trace.length)
      }
      const swipe=regions&&z&&op?.type==='swipe'?swipePlot():null
      if(regions&&!swipe)art+='<g class="tpEffect">'
      if(regions&&z&&op?.type==='position'){
        const track=tracks.get(z.id)
        const point=track&&!track.reenter?track.last:null
        art+=touchRegionView.position([px(z.x),py(z.y),W*z.w/100,H*z.h/100],point?[px(point[0]),py(point[1])]:null)
        const coords=body.querySelector('.tpPositionInfo .tpCoordinates')
        if(coords)updateTouchCoordinates(coords,point?track.position[0]:null,point?track.position[1]:null)
      }else if(regions&&z&&op&&M.isVector(op)){
        const center=[z.x+z.w/2,z.y+z.h/2]
        const start=tracks.get(z.id)?.start||center
        const geometry=op.type==='stick'?M.geometry(z,op,start,aspect):null
        const speed=op.type==='delta'
        const [cx,cy]=geometry?geometry.origin:speed?center:start
        const radius=op.type==='stick'?op.reach!=='edge'?op.radius*H/100:Math.min(z.w*W,z.h*H)/200:
          (op.distance||op.guard||0)*H/100
        if(radius&&op.reach!=='edge')art+=dot(...(speed?start:[cx,cy]),radius,'tpRange')
        // Speed is a fraction of a reference span per second, not the
        // distance from the finger to the centre of the physical area.
        const scale=speed?Math.min(z.w*W,z.h*H)/200*.72:radius
        if(speed)art+=dot(cx,cy,scale,'tpRange')
        if(op.range)art+=rangePlot(cx,cy,scale,geometry)
        if(!editingRanges&&op.type==='stick'&&M.landingZone(op)){
          const [u,v]=M.landingAxes(z,op,aspect)
          const rx=W*u/100,ry=H*v/100
          const x=px(center[0]),y=py(center[1])
          art+='<ellipse class="tpRange" cx="'+x+'" cy="'+y+'" rx="'+rx+'" ry="'+ry+'"/>'
          if(!marks.length)art+='<g data-landing="" style="cursor:ns-resize">'+
            shape(x-5,y+ry-5,10,10,'fill="var(--face)" stroke="var(--ink)" stroke-width="2"')+
            shape(x-12,y+ry-12,24,24,'fill="transparent"')+'</g>'
        }
        if(speed){
          const sample=tracks.get(z.id)?.velocity
          if(sample?.travel){
            const [dx,dy]=stickXY(sample.angle,scale*sample.travel/100)
            velocity=line(px(cx),py(cy),px(cx)+dx,py(cy)+dy,'tpVelocity')
            velocity+=shape(px(cx)+dx-5,py(cy)+dy-5,10,10,'fill="var(--marker)" pointer-events="none"')
          }
        }
        if(op.type==='stick'){
          if(geometry.neutral)art+=dot(cx,cy,geometry.neutral*H/100,'tpDead')
          const active=tracks.get(z.id)
          if(active&&!active.reenter){
            art+=line(px(cx),py(cy),px(active.last[0]),py(active.last[1]),'tpGuide')
            if(M.landingZone(op))originLabel=geometry.useLanding?'落点中心 · ':'区域中心 · '
          }
        }
        art+=shape(px(cx)-4,py(cy)-4,8,8,'fill="var(--face)" pointer-events="none"')
        if(!editingRanges&&rangeKey()&&!marks.length&&(!speed||radius>0)){
          const x=px(cx)+(cx>50?-1:1)*radius
          art+='<g data-radius="" style="cursor:ew-resize">'+
            shape(x-6,py(cy)-6,12,12,'fill="var(--signal)" stroke="var(--face)" stroke-width="2"')+
            shape(x-16,py(cy)-16,32,32,'fill="transparent"')+'</g>'
        }
      }
      if(!input&&['fixed','move'].includes(stage)){
        if(stage==='move'&&out.move==='stick')art+=dot(out.x,out.y,H*out.radius/100,'tpRange')
        const [u,v]=marks[0]||[out.x,out.y]
        art+=line(px(u),Y,px(u),Y+H,'tpGuide')+line(X,py(v),X+W,py(v),'tpGuide')
        if(!marks.length&&!companion)art+=dot(u,v,10,'tpFinger')
        const other=partnerPoint()
        if(other)art+=dot(...other,10,'tpPrior')
      }
      if(regions&&!swipe)art+='</g>'
      art+=captions
      const raw=input&&!regions
      if(raw)art+=monitor.draw(q('.tpContacts'),px,py,pressed)
      if(!raw&&trace.length>1)art+='<polyline points="'+trace.map(([u,v])=>px(u)+','+py(v)).join(' ')+'" class="tpTrace"/>'
      art+=velocity
      if(!raw)for(const point of marks){
        const [u,v]=point
        art+=ignoredMarks.has(point)?dot(u,v,8,'tpIgnored'):dot(u,v,pressed?15:10,'tpFinger')
      }
      art+='</g><g class="tpEdge '+(pressed?'down':'')+'">'+area+'</g>'
      if(!circle){
        for(const x of [X,X+W])for(const y of [Y,Y+H]){
          const i=x===X?-1:1,j=y===Y?-1:1
          art+='<path class="tpCorner" d="M'+(x+10*i)+' '+(y-12*j)+'v'+22*j+'h'+(-22*i)+'"/>'
        }
      }
      if(regions&&z){
        for(const [i,j] of [[0,0],[0,1],[1,0],[1,1]]){
          const u=px(z.x+z.w*i),v=py(z.y+z.h*j)
          art+='<g class="tpHandle" data-handle="'+i+j+'" style="cursor:'+(i===j?'nwse':'nesw')+'-resize">'+
            shape(u-6,v-6,12,12,'fill="var(--signal)" stroke="var(--face)" stroke-width="2"')+
            shape(u-15,v-15,30,30,'fill="transparent"')+'</g>'
        }
      }
      // A gesture may extend beyond the glass. Only a region resize keeps
      // the view fixed, so the corners stay attached to the pointer.
      if(swipe)art+='<g class="tpEffect">'+swipe.art+'</g>'
      if(!drag||drag.origin)plot.setAttribute('viewBox',swipe?.viewBox||'0 0 620 370')
      plot.innerHTML=art
      plot.classList.toggle('tpEditable',regions)
      const now=performance.now()
      for(const row of body.querySelectorAll('[data-row-id]')){
        const lit=row.classList.contains('tpBinding')&&selectedBatch()
          ?selection().some(v=>hit.get(v.id)>now):hit.get(row.dataset.rowId)>now
        row.classList.toggle('tpLit',lit)
      }
      display.classList.toggle('lit',flash>now)
      const selected=regions&&z?z:null
      const loc=marks[0]||(!input&&['move','fixed'].includes(stage)?[out.x,out.y]:null)
      if(regions&&op?.type==='swipe')footer()
      display.textContent=raw?marks.length+' 个触点':originLabel+reading||(loc?'X '+Math.round(loc[0])+'　Y '+Math.round(loc[1])+' %':
        selected?selected.w+'% × '+selected.h+'%':pressed?'已按下':regions?'':'等待触摸')
    }
    function updateRect(next){
      if(circle&&Math.hypot(next.x+next.w/2-50,next.y+next.h/2-50)>50)return
      if(!surface.overlap&&surface.zones.some(a=>a!==z&&overlap(next,a))){
        regionHint('区域不能重叠，可开启「允许重叠」');return
      }
      regionHint('')
      Object.assign(z,next)
      const rect=rail.querySelector('[aria-pressed=true] rect')
      for(const [key,value] of Object.entries(next))rect.setAttribute(({w:'width',h:'height'})[key]||key,value)
      draw()
    }
    function at(e,el){
      if(el===press){
        const rect=el.getBoundingClientRect()
        return [clamp((e.clientX-rect.left)*100/rect.width),clamp((e.clientY-rect.top)*100/rect.height)]
      }
      const p=new DOMPoint(e.clientX,e.clientY).matrixTransform(drag?.inverse||plot.getScreenCTM().inverse())
      if(drag?.origin)return [(p.x-X)*100/W,(p.y-Y)*100/H]
      return [clamp((p.x-X)*100/W),clamp((p.y-Y)*100/H)]
    }
    function dragPlot(e){
      if(!drag||!plot.hasPointerCapture(e.pointerId))return
      const [u,v]=at(e,plot)
      if(!input){
        if(stage==='move'&&out.move==='absolute'){marks=[[u,v]];draw();return}
        out.x=Math.round(u);out.y=Math.round(v);controls();draw();return
      }
      if(drag.landing){
        const span=(op.startZone||op.origin)==='circle'?Math.min(z.w*aspect,z.h):z.h
        params().zone=Math.round(clamp((v-z.y-z.h/2)*200/span,1,100))
        controls();draw();return
      }
      if(drag.range){
        const dx=(u-drag.x)*W/100-drag.dx,dy=(v-drag.y)*H/100-drag.dy
        const geometry=op.type==='stick'?M.geometry(z,op,[drag.x,drag.y],aspect):null
        const neutral=geometry?geometry.neutral*H/100:0
        const span=geometry&&op.reach==='edge'&&(dx||dy)?geometry.reach(dx,dy)*H/100:drag.span
        if(drag.range!=='finish'&&drag.range!=='begin'){
          const value=Math.round((Math.hypot(dx,dy)-neutral)*100/Math.max(1e-6,span-neutral))
          for(const {range:r} of selection())rangeEditor.setEdge(r,drag.range,value)
          refreshRangePlot();return
        }
        const el=q('[data-field="'+drag.range+'"] input[type=number]')
        el.value=stickTurn(-Math.atan2(dx,-dy)*180/Math.PI)||(drag.range==='finish'?360:0)
        setField(el);return
      }
      if(drag.origin){
        const next=M.swipeVector(u-drag.origin[0],v-drag.origin[1],aspect,op.ways)
        z.input.distance=Math.round(clamp(next.distance,1,100))
        if(op.ways!=='free'&&next.distance>=2){
          op=M.ports(z).find(v=>v.direction===next.direction)||op
          for(const el of body.querySelectorAll('.tpPort'))el.ariaPressed=String(el.dataset.rowId===op.id)
          updateLink()
        }
        controls();draw();return
      }
      if(drag.field){
        params()[drag.field]=Math.round(clamp(Math.abs(u-drag.cx)*aspect,drag.field==='guard'?0:1,drag.field==='guard'?80:100))
        controls();draw();return
      }
      const {x,y,w,h,corner}=drag
      const dx=Math.round(u-drag.u),dy=Math.round(v-drag.v)
      if(!corner)updateRect({x:clamp(x+dx,0,100-w),y:clamp(y+dy,0,100-h),w,h})
      else{
        const l=corner[0]==='0'?clamp(x+dx,0,x+w-10):x
        const r=corner[0]==='1'?clamp(x+w+dx,x+10,100):x+w
        const top=corner[1]==='0'?clamp(y+dy,0,y+h-10):y
        const bottom=corner[1]==='1'?clamp(y+h+dy,y+10,100):y+h
        updateRect({x:l,y:top,w:r-l,h:bottom-top})
      }
    }
    plot.onpointerdown=e=>{
      if(e.button||!e.isPrimary||input&&!editingRegions()||!input&&!['fixed','move'].includes(stage))return
      motion.stop();resetTrial()
      const [u,v]=at(e,plot)
      const pick=e.target.closest('[data-pick]')
      if(input&&pick){selectZone(z,pick.dataset.pick);return}
      const edge=e.target.closest('[data-range]')
      if(input&&e.target.closest('[data-landing]'))drag={landing:true}
      else if(input&&edge)drag={range:edge.dataset.range,span:+edge.dataset.span,
        x:z.x+z.w/2,y:z.y+z.h/2,dx:+edge.dataset.dx||0,dy:+edge.dataset.dy||0}
      else if(input&&e.target.closest('[data-swipe]')){
        // Zooming to reveal the tip must not feed back into distance edits.
        drag={origin:M.swipeGuide(z,op,aspect).start,inverse:plot.getScreenCTM().inverse()}
      }
      else if(input&&e.target.closest('[data-radius]'))drag={field:rangeKey(),cx:z.x+z.w/2}
      else if(input){
        const corner=e.target.closest('[data-handle]')?.dataset.handle
        const area=surface.zones.find(a=>a.id===e.target.closest('[data-area]')?.dataset.area)
        if(!area&&!corner)return
        if(area&&area!==z){selectZone(area)}
        drag={u,v,corner,x:z.x,y:z.y,w:z.w,h:z.h}
      }else drag={}
      plot.setPointerCapture(e.pointerId)
      if(!drag.origin&&!drag.range&&!drag.landing)dragPlot(e)
    }
    plot.onpointermove=dragPlot
    plot.onlostpointercapture=()=>{if(drag){
      if(!input&&stage==='move'&&out.move==='absolute')marks=[]
      drag=null;persist();draw()
    }}
    function selectZone(area,port){
      pendingType=''
      if(area!==z)editingRanges=false
      z=area;groupMode=false
      if(z){
        const rows=M.ports(z)
        op=rows.find(o=>o.id===port)||rows.find(o=>owners(o).includes(current))||rows[0]
      }else op=null
      renderPanel()
      q('.tpSettings')?.scrollTo(0,0)
    }
    function switchType(type){
      pendingType=''
      groupMode=editingRanges=false
      delete z.alternateVector
      delete z.landingShape
      delete z.defaultOrigin
      delete z.centerStart
      delete z.alternateRanges
      z.input=M.splitInput(M.regionInput(type))
      op=M.ports(z)[0]
      change(true)
    }
    function openRanges(open){
      groupMode=open&&M.vectorMode(z.input)==='eight'&&!separateDirections()
      editingRanges=open
      renderPanel()
      q('.tpSettings').scrollTop=0
    }
    function usePreset(kind,key){
      const mode=M.vectorMode(z.input)
      if(mode===kind)return
      const replacement=M.vectorPreset(z,kind,k=>owners({id:k})[0])
      if(!replacement)return regionHint('已有单独绑定的范围，请先在范围设置中解除绑定。')
      if((mode==='custom'||z.input.slots.some(({range:r})=>r.lo>0||r.hi<100))&&waitingDelete!==kind){
        waitingDelete=kind;key.textContent='确认切换'
        return regionHint('切换将替换原有范围。再次点击确认。')
      }
      z.alternateRanges=replacement.previous
      z.input.slots=replacement.slots
      op=M.ports(z)[0]
      persist(replacement)
      renderPanel(true)
    }
    function panelClick(e){
      const key=e.target.closest('button')
      if(!key)return
      const {cmd,id:rowId,toggle:flag,stage:next,key:k,value:v}=key.dataset
      const p=params()
      if(cmd==='tab'){
        if(stage===next)return
        editingRanges=groupMode=false
        stage=next;pendingType=''
        if(input)renderPanel('flow')
        else{out.mode=next;change(true)}
        body.scrollTop=0;return
      }
      if(flag){
        if(flag==='raw'){
          surface.raw=!surface.raw;pendingType=''
          change();body.scrollTop=0;return
        }
        if(flag==='overlap'&&surface.overlap&&surface.zones.some((a,i)=>surface.zones.some((b,j)=>i<j&&overlap(a,b))))return regionHint('已有区域重叠。请先移开或缩小区域，再关闭开关。')
        if(flag==='customStart'){M.setLandingRange(z,!M.landingZone(p));change(true);return}
        if(flag==='limitStart'){M.restrictStart(p,!M.restricted(p));change();return}
        if(flag==='customReach'){p.reach=p.reach==='edge'?'radius':'edge';change();return}
        const target=flag==='overlap'?surface:p
        target[flag]=!target[flag];change();return
      }
      if(cmd==='resetOrientation'){
        Object.assign(surface,{flipX:false,flipY:false,angle:0})
        change();return
      }
      if(cmd==='ranges'){openRanges(!editingRanges);return}
      if(cmd==='convertVector'){
        M.setVectorBasis(z,'stick')
        change(true);return
      }
      if(cmd==='set'){
        if(k==='vectorMode'){usePreset(v,key);return}
        if(k==='origin'){M.setOrigin(z,v);change();return}
        if(k==='startZone'){M.setLandingShape(p,v);change();return}
        if(k==='ways'){
          if(!M.setWays(p,v,id=>owners({id}).length))return regionHint('请先解除斜向绑定，再切到四向。')
          refreshSlot();change(true);return
        }
        if(k==='exclusive'){M.setTiming(z.input.gestures,v==='true');change();return}
        p[k]=typeof p[k]==='boolean'?v==='true':typeof p[k]==='number'?Number(v):v
        change();return
      }
      if(cmd==='group'){groupMode=!groupMode;renderPanel();return}
      if(cmd==='dropRange'){
        const remove=op.range.batch?M.ports(z).filter(v=>v.range.batch===op.range.batch):[op]
        if(waitingDelete!=='range'&&remove.some(v=>owners(v).length)){
          waitingDelete='range';key.textContent='确认删除并解除绑定';return
        }
        z.input.slots=z.input.slots.filter(v=>!remove.some(r=>r.id===v.id))
        if(!z.input.slots.length)M.addRanges(z.input,'whole')
        groupMode=false;refreshSlot();change();return
      }
      if(cmd==='addZone'){addZone();return}
      if(cmd==='locate'){
        const port=key.dataset.rowId
        const area=surface.zones.find(a=>M.ports(a).some(o=>o.id===port))
        if(area===z&&key.matches('.laneName')){
          op=M.ports(area).find(v=>v.id===port)
          pendingType='';renderPanel()
          q('.tpGestures .editing .laneName')?.focus({preventScroll:true})
          const controls=q('.tpGestureParams')
          controls.scrollIntoView({block:'nearest'})
        }else if(area)selectZone(area,port)
        return
      }
      if(cmd==='zone'){
        const zone=surface.zones.find(a=>a.id===rowId)
        if(zone!==z)selectZone(zone)
        return
      }
      if(cmd==='rename'){
        const el=document.createElement('input')
        el.className='tpName';el.maxLength=12;el.value=z.name;el.setAttribute('aria-label','区域名称')
        key.parentElement.replaceChildren(el);el.focus();el.select()
        el.onkeydown=e=>{
          e.stopPropagation()
          if(e.key==='Escape'){e.preventDefault();el.value=z.name;el.blur()}
          if(e.key==='Enter'&&!e.isComposing)el.blur()
        }
        el.onblur=()=>{if(el.value.trim())z.name=el.value.trim();change()}
        return
      }
      if(cmd==='acceptType'){switchType(pendingType);return}
      if(cmd==='cancelType'){pendingType='';renderPanel();return}
      if(cmd==='deleteZone'){
        if(waitingDelete!=='zone'){
          waitingDelete='zone';key.textContent='确认删除';setMessage('删除会解除本区域在当前配置中的绑定');return
        }
        surface.zones.splice(surface.zones.indexOf(z),1)
        pendingType='';groupMode=editingRanges=false;z=surface.zones[0];op=z&&M.ports(z)[0];change();return
      }
      if(cmd==='center'){out.x=50;out.y=50;change()}
    }
    body.onclick=panelClick
    if(flow){
      flow.onclick=panelClick
      flow.onkeydown=e=>navigateInstrumentStages(e,flow)
    }else bank.onclick=panelClick
    if(rail){
      rail.onclick=panelClick
      rail.onwheel=e=>{
        const list=e.target.closest('.tpList')
        if(!list||list.scrollWidth<=list.clientWidth||!e.deltaY)return
        e.preventDefault();list.scrollLeft+=e.deltaY
      }
    }
    body.onchange=e=>{
      const k=e.target.dataset.menu,v=e.target.value
      if(k==='addRange'){
        const slot=M.addRanges(z.input,v)
        op=M.ports(z).find(r=>r.id===slot);groupMode=!!op.range.batch
        change();return
      }
      if(k==='type'){
        if(M.ports(z).some(o=>owners(o).length)){
          pendingType=v;renderPanel()
        }else switchType(v)
        return
      }
      if(k){
        const p=params()
        p[k]=typeof p[k]==='number'?Number(v):v
        change()
      }else if(e.target.type==='number'){setField(e.target);controls()}
    }
    function setField(el){
      const k=el.closest('[data-field]').dataset.field
      const p=params()
      if(!Number.isFinite(el.valueAsNumber))return
      const value=Math.round(clamp(el.valueAsNumber,+el.min,+el.max))
      if(op?.range&&['begin','finish'].includes(k)){
        const r=op.range,side=k==='begin'?'end':'start'
        const delta=stickDelta((k==='begin'?regionStart(r):regionEnd(r))-value)
        if(r.linked)stickSeam(M.ports(z).map(v=>v.range).filter(t=>t.batch===r.batch),r,side,delta,M.domain)
        else{
          const width=clamp(r.width+(side==='end'?delta:-delta),1,360)
          if(side==='start')r.start=stickTurn(r.start+r.width-width)
          r.width=width
        }
        el.value=k==='begin'?regionStart(r):regionEnd(r)
      }else{
        if(k==='dead'){delete p.shape;delete p.end}
        el.value=p[k]=value
      }
      motion.stop();controls();persist();draw()
    }
    body.oninput=e=>{if(e.target.type==='range')setField(e.target)}
    body.onkeydown=e=>{
      e.stopPropagation()
      if(e.key==='Enter'&&e.target.type==='number')e.target.blur()
    }
    function resetTrial(){
      cancelAnimationFrame(frame);trial=null;live=false;latched=false;pressed=false
      flash=0;reading='';trace=[];marks=[];previous=null;priorPoint=null
      ignoredMarks.clear();tracks.clear();contactTracks.clear();edges.clear();events.clear();hit.clear();points.clear();monitor?.reset()
      play.textContent='演示';play.classList.remove('playing')
      delete b.dataset.manual;pose(b,0,0,false,[])
    }
    function record(map,key,down,now){
      const list=map.get(key)||[]
      const active=list.at(-1)?.[1]===null
      if(down&&!active)list.push([now,null])
      if(!down&&active)list.at(-1)[1]=now
      if(list.length)map.set(key,list.filter(([,b])=>b==null||now-b<4000))
      return list
    }
    function buttonSample(area,down,t){
      const over=marks.some(pt=>contains(area,pt))
      const group=area.input.gestures
      const held=area.input.type==='contact'?over:down&&(over||area.w===100&&area.h===100)
      const intervals=record(edges,group,held,t)
      const enabled=buttonRows.map(v=>group[v]===op||owners(group[v]).length>0)
      if(!enabled.some(Boolean))return over
      const policy={...group['组合键'],hold:group['长按'].hold,doubleMs:group['双击'].doubleMs,releaseMs:group['松开'].releaseMs}
      if(!enabled[4])policy.members=[]
      const timeline=keyPreview(intervals,events,policy,t,enabled)
      buttonRows.forEach((v,i)=>{
        if(!enabled[i])return
        const row=group[v]
        if(!timeline[i+1].some(([a,b])=>t>=a&&(b===null||t<=(b??a+180))))return
        hit.set(row.id,t+160)
        if(row===op){flash=t+160;reading=title(row)}
      })
      return over
    }
    function lightPort(area,id){
      const until=performance.now()+180
      hit.set(id,until)
      if(area===z)flash=until
    }
    function swipeSample(area,contacts,t){
      if(!contactTracks.has(area.id))contactTracks.set(area.id,new Map())
      const slots=M.ports(area)
      const assigned=slots.filter(v=>owners(v).length)
      const active=assigned.length?assigned:slots.filter(v=>v.id===op?.id)
      const {current,hits}=M.swipeFrame(area,{...area.input,slots:active},contactTracks.get(area.id),contacts,t,aspect)
      if(!current){tracks.delete(area.id);return false}
      tracks.set(area.id,current)
      if(area===z)reading=current.swipe.label
      for(const v of active)if(v.ways==='free'?hits.size:hits.has(v.direction))lightPort(area,v.id)
      return true
    }
    function inputSample(samples,down,t){
      ignoredMarks.clear()
      pressed=down
      const raw=!editingRegions()
      marks=samples.map(([u,v])=>raw||trial?.demo?[u,v]:M.orient([u,v],surface))
      if(raw){
        monitor.sample(samples)
        return
      }
      for(const item of candidates)record(events,item.id,trial?.demo?op?.members?.includes(item.id):sourceActive(item),t)
      const downHere=new Set()
      let contacts
      for(const area of surface.zones){
        if(M.isButton(area.input)){
          if(buttonSample(area,down,t))downHere.add(area.id)
          continue
        }
        const row=area.input
        if(row.type==='swipe'){
          contacts??=new Map(samples.map((s,i)=>[s[2],marks[i]]))
          if(swipeSample(area,contacts,t))downHere.add(area.id)
          continue
        }
        contacts??=new Map(samples.map((s,i)=>[s[2],marks[i]]))
        if(!contactTracks.has(area.id))contactTracks.set(area.id,new Map())
        const fingers=contactTracks.get(area.id)
        const {current:track,value:result,rejected}=M.continuousFrame(area,row,fingers,contacts,t,aspect)
        if(area===z&&M.restricted(row))for(const [id,point] of contacts)
          if(!fingers.get(id)?.beganInside)ignoredMarks.add(point)
        if(!track){
          tracks.delete(area.id)
          if(rejected){
            for(const port of M.ports(area))hit.delete(port.id)
            if(area===z){flash=0;reading='请抬手，在虚线内重新落指'}
          }
          continue
        }
        tracks.set(area.id,track)
        downHere.add(area.id)
        const slots=M.ports(area)
        const batch=area===z&&selectedBatch()
        const active=slots.filter(v=>v.id===op?.id||batch&&v.range?.batch===batch||owners(v).length)
        const latched=track.activeBands??=new Set()
        for(const v of active){
          const fired=v.range?(result.x||result.y)&&stickSample(v.range,result.travel,result.angle,M.domain,latched.has(v.id)):row.type==='position'&&result.x!=null
          if(fired)latched.add(v.id)
          else latched.delete(v.id)
          if(fired)lightPort(area,v.id)
        }
        if(row.type==='position')track.position=[result.x,result.y]
        if(row.type==='delta')track.velocity=result
        if(area===z&&result.label)reading=M.isVector(row)&&result.travel!=null?
          (row.type==='delta'?'速度 ':'行程 ')+Math.round(result.travel)+' %':result.label
      }
      if(marks.length&&!downHere.size&&!reading)reading='区域外'
    }
    function outputSample(samples,down,t){
      const sample=samples[0]
      if(stage==='click'){
        pressed=(out.latch&&!trial?.demo?latched:!!(sample||down))&&(!out.repeat||((t-(trial?.start??0))*out.hz/1000)%1<.5)
        marks=[];reading=pressed?'已按下':'已松开'
      }else if(stage==='raw'){
        marks=samples;pressed=down
      }else if(sample){
        let pt=sample
        if(stage==='move'&&out.move==='relative'){
          pt=previous?[pt[0]-previous[0],pt[1]-previous[1]]:[0,0]
          previous=sample
        }
        const occupied=!companion?[]:companion.mode==='raw'?[1,2]:[M.claim(companion.slot)]
        const slot=M.claim(out.slot,occupied)
        if(!slot){marks=[];reading='触点已占用';return}
        priorPoint=M.point(out,pt,priorPoint)
        marks=[priorPoint]
        reading='0'+slot+'　X '+Math.round(marks[0][0])+'　Y '+Math.round(marks[0][1])+' %'
      }else{marks=[];previous=null;priorPoint=null}
    }
    function sample(samples,down,t){
      reading=''
      if(input)inputSample(samples,down,t)
      else outputSample(samples,down,t)
      const next=ignoredMarks.size?marks.find(point=>!ignoredMarks.has(point)):marks[0]
      if(!next&&ignoredMarks.size)trace=[]
      const last=trace.at(-1)
      if(next&&(!last||last[0]!==next[0]||last[1]!==next[1]))trace=[...trace.slice(-55),next]
      if(!live||!input){
        const other=partnerPoint()
        const fingers=other?[other,...marks]:marks
        pose(b,0,0,pressed,fingers.map(([x,y])=>[x/100,y/100]))
      }
      draw()
    }
    function loop(t){
      if(!trial)return
      const elapsed=t-trial.start
      let data=[...points].map(([id,[x,y]])=>[x,y,id])
      let down=trial.down||false
      if(trial.demo){
        if(elapsed>2400){resetTrial();draw();return}
        const region=editingRegions()&&z?z:{x:0,y:0,w:100,h:100}
        const {x,y,w,h}=region,progress=clamp((elapsed-250)/1250,0,1)
        const angle=Math.PI*.34
        data=elapsed>1930?[]:[[x+w*(.5+Math.sin(angle)*progress*.43),y+h*(.5-Math.cos(angle)*progress*.43),1]]
        if(editingRegions()&&op?.type==='swipe'&&data.length){
          const {start,dx,dy,length}=M.swipeGuide(z,op,aspect)
          if(elapsed<300)data=[]
          else{
            trial.landing??=t
            const travel=length*clamp((t-trial.landing)/1000,0,1)
            data=[[start[0]+dx*travel,start[1]+dy*travel,1]]
          }
        }
        if(editingRegions()&&op?.trigger==='双击'&&elapsed>110&&elapsed<185)data=[]
        down=!!data.length&&(!input||op?.type==='click')
        if((stage==='raw'||passing())&&data.length){
          if(input){
            down=elapsed>=1200&&elapsed<1670
            data=[[21+54*progress,42-20*progress,1],[79-54*progress,58+20*progress,2]]
          }else data.push([72-40*progress,74,2])
        }
      }
      if(!lastFrame||t-lastFrame>=25){
        // Slow down fast demonstrations visually but evaluate the recognizer
        // with the corresponding sample clock.
        let stamp=t
        if(trial.demo&&trial.landing!=null&&op?.swipeMs){
          stamp=trial.landing+Math.floor((t-trial.landing)*Math.min(1,op.swipeMs/1250))
        }
        sample(data,down,stamp);lastFrame=t
      }
      if(!points.size&&!trial.demo&&!latched&&t>trial.until){
        trial=null;delete b.dataset.manual;return
      }
      frame=requestAnimationFrame(loop)
    }
    function start(demo=false){
      motion.stop()
      if(demo||trial?.demo)resetTrial()
      if(!trial){trial={start:performance.now(),demo,until:0};frame=requestAnimationFrame(loop)}
      trace=[];live=false;b.dataset.manual='1'
      if(demo){play.textContent='停止';play.classList.add('playing')}
    }
    play.onclick=()=>{if(trial?.demo){resetTrial();draw()}else start(true)}
    press.onpointerdown=e=>{
      if(e.button)return
      start()
      if(!input&&stage==='click'&&out.latch)latched=!latched
      press.setPointerCapture(e.pointerId)
      press.onpointermove(e)
    }
    press.onpointermove=e=>{
      if(!trial||!press.hasPointerCapture(e.pointerId))return
      points.set(e.pointerId,at(e,press))
      trial.down=e.ctrlKey
      sample([...points].map(([id,[x,y]])=>[x,y,id]),trial.down,performance.now())
    }
    press.onlostpointercapture=e=>{
      points.delete(e.pointerId)
      if(!trial)return
      trial.down=false;trial.until=performance.now()+Math.max(350,op?.doubleMs||0,op?.releaseMs||0)+220
      sample([...points].map(([id,[x,y]])=>[x,y,id]),false,performance.now())
    }
    detail.touchSample=(contacts,click)=>{
      if((trial&&!trial.tail)||(!input&&stage!=='raw')||!live&&!contacts.length&&!click)return
      if(trial?.tail){cancelAnimationFrame(frame);trial=null;delete b.dataset.manual}
      if(!live){motion.stop();trace=[]}
      live=true
      // Devices without contact IDs can report the same default ID for
      // every finger. Keep those points separate without changing unique IDs.
      const seen=new Set()
      sample(contacts.map(([x,y,k],i)=>{
        const key=k==null||seen.has(k)?'slot-'+i:k
        seen.add(key)
        return [x*100,y*100,key]
      }),click,performance.now())
      if(!contacts.length&&!click){
        live=false
        start()
        trial.tail=true
        trial.until=performance.now()+2200
      }
    }
    function stop(){resetTrial();draw()}
    window.addEventListener('blur',stop)
    setupStrip()
    press.onwheel=link.onwheel=e=>{if(!e.buttons&&!e.ctrlKey&&!e.metaKey)wheel.onwheel(e)}
    link.onclick=bindSelected
    q('#back').onclick=()=>exit()
    detail.refreshAction=()=>{
      const switched=editOwner!==profile()||lastAction!==db.actionIds[current]
      if(editOwner!==profile()){
        editOwner=profile()
        if(input){
          surface=M.surface()
          z=surface.zones[0];op=z&&M.ports(z)[0]
        }
      }
      if(input){
        const p=bound(current)&&saved(current)
        const target=p?.touchInput?.[0]
        // An unbound gesture can be the one currently being edited.
        if(target&&(switched||!op)){
          z=surface.zones.find(a=>M.ports(a).some(o=>o.id===target.op.id))||z
          op=z&&(M.ports(z).find(o=>o.id===target.op.id)||M.ports(z)[0])
        }
        if(switched&&(target||p?.passTouch))stage='zones'
      }else{
        out=settingsFor(mode,id).touchOutput||M.output();stage=out.mode
      }
      if(switched)groupMode=editingRanges=false
      pendingType='';lastAction=db.actionIds[current];renderPanel();drawStrip()
      if(switched)q('.tpGestures .editing')?.scrollIntoView({block:'nearest'})
    }
    detail.onclose=()=>{
      body.querySelector('.radialControls')?.finish()
      if(drag)persist()
      motion.stop();resetTrial();detachFocus();dismiss()
      window.removeEventListener('blur',stop)
      delete detail.touchSample;delete detail.refreshAction
      detail.classList.remove('depthFocus','gyroFocus','buttonFocus','analogFocus','touchFocus')
    }
    detail.refreshAction()
    detail.focus({preventScroll:true})
  }
  return {setup,connect}
})()
