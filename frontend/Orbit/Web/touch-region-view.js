// View-only labels and miniature layouts. Coordinates are expressed in the
// same surface percentages as the editor, independent of screen scale.
const touchRegionView=(()=>{
  const M=touchModel
  const areaType=a=>M.isVector(a.input)?M.types.stick:M.types[a.input.type]
  const gesture=o=>o.trigger==='按下'?(o.type==='click'?'普通按压':'普通触摸'):o.trigger
  function label(o){
    if(M.isButton(o))return gesture(o)
    if(o.type==='swipe')return o.ways==='free'?'任意方向':'向'+M.directions[o.direction]
    return o.range?stickSummary([o.range]):M.types[o.type]
  }
  function compactBindings(area,items){
    if(items.length===4&&M.isVector(area.input)&&M.vectorMode(area.input)==='eight'&&
      items.every(v=>v.owner===items[0].owner))return [{name:items[0].name,label:'八向'}]
    return items
  }
  function tab(area,entries,selected){
    const items=compactBindings(area,entries)
    const summary=items.map(v=>v.label+' · '+v.name).join('，')
    const text=escapeText(area.name+' · '+areaType(area)+' · '+(summary||'未绑定'))
    return '<button type="button" data-cmd="zone" data-id="'+escapeText(area.id)+'" aria-pressed="'+selected+
      '" title="'+text+'" aria-label="'+text+'">'+
      '<svg viewBox="0 0 100 100" aria-hidden="true" preserveAspectRatio="none">'+
      '<rect x="'+area.x+'" y="'+area.y+'" width="'+area.w+'" height="'+area.h+'"/></svg>'+
      '<span>'+escapeText(area.name)+'</span><em>'+escapeText(areaType(area))+'</em>'+
      (items.length?'<small>'+items.length+'</small>':'')+'</button>'
  }
  function legend(area,entries,x,y,w,h,selected){
    const items=compactBindings(area,entries)
    const width=Math.floor((w-24)/17)
    const fit=(s,n=width)=>escapeText(s.length<=n?s:s.slice(0,Math.max(1,n-1))+'…')
    const count=Math.min(items.length,Math.floor((h-44)/27))
    const idle=!items.length&&selected&&h>152
    const caption=area.name+' · '+areaType(area)
    const top=y-count*13.5+(idle?37:0)
    let s='<g class="tpLegend'+(selected?' current':'')+'" text-anchor="middle" transform="translate('+x+' '+top+')">'
    if(idle){
      // Pixel fingertip and contact marks, drawn at the device artwork scale.
      s+='<g transform="translate(-33 -84) scale(3)" stroke="none" shape-rendering="crispEdges">'+
        '<path fill="var(--signal)" d="M7 0h2v3H7zM2 2h2v1h1v2H3V4H2zM12 2h2v2h-1v1h-2V3h1zM0 7h3v2H0zM13 7h3v2h-3z"/>'+
        '<path fill="var(--face)" d="M7 5h2v1h1v5h2v1h3v1h3v1h2v5h-1v2h-1v1H8v-1H6v-2H4v-2H2v-2h3v1h1V6h1z"/></g>'
    }
    s+='<text y="6">'+fit(caption.length>width?area.name:caption)+'</text>'
    for(let i=0;i<count;i++){
      const {label,name}=items[i]
      const row=i===count-1&&items.length>count?'另有 '+(items.length-i)+' 项绑定':
        escapeText(label)+'  →  <tspan>'+fit(name,Math.max(2,width-label.length-2))+'</tspan>'
      s+='<text class="tpLegendRow" y="'+(34+i*27)+'">'+row+'</text>'
    }
    return s+'</g>'
  }
  // Smaller areas are drawn last. Give the selected label first choice of
  // position when multiple regions share an edge or overlap completely.
  function captions(layers,selected,op,index,px,py,idle){
    const labels=[]
    let art=''
    for(const a of [selected,...layers.filter(v=>v!==selected)].filter(Boolean)){
      const w=px(a.w)-px(0),h=py(a.h)-py(0)
      if(w<48||h<24)continue
      const x=px(a.x+a.w/2),top=py(a.y),items=index.get(a)||[]
      const guides=a===selected&&!M.isButton(a.input)
      if(!guides&&idle&&w>=158&&h>=105&&!layers.some(b=>b!==a&&M.overlap(a,b))){
        art+=legend(a,items,x,top+h/2,w,h,a===selected)
        continue
      }
      if(guides&&h<142)continue
      const caption=a.name+' · '+areaType(a),limit=Math.floor((w-18)/15)
      let label=caption.length<=limit?caption:a.name
      if(label.length>limit)label=label.slice(0,Math.max(1,limit-1))+'…'
      const half=label.length*7.5+5
      const swipe=a===selected&&op?.type==='swipe'
      if(swipe&&op.distance*(py(1)-py(0))>h-80)continue
      const below=swipe&&op.ways!=='free'&&[7,0,1].includes(op.direction)
      for(let offset=25;offset<h-4;offset+=21){
        const y=top+(below?h-offset+12:offset)
        if(labels.some(b=>Math.abs(b.y-y)<20&&Math.abs(b.x-x)<half+b.half))continue
        labels.push({x,y,half})
        art+='<text class="tpCaption '+(a===selected?'current':'')+'" x="'+x+'" y="'+y+'" text-anchor="middle">'+escapeText(label)+'</text>'
        break
      }
    }
    return art
  }
  // Keep the physical pad, grid and other regions out of both snapshots.
  function isolate(copy,local){
    const parts=local?'.tpEffect,.tpCaption.current,.tpLegend.current':'.tpZone,.tpEffect,.tpCaption,.tpLegend'
    copy.replaceChildren(...copy.querySelectorAll(':scope > defs,'+parts))
  }
  function position([x,y,w,h],point){
    const [u,v]=point||[x+w/2,y+h/2]
    const guides='<path class="tpGuide" d="M'+x+' '+v+'h'+w+'M'+u+' '+y+'v'+h+'"/>'
    const labels=w>=168&&h>=110&&!point?
      '<text x="'+(x+13)+'" y="'+(y+46)+'">0%, 0%</text>'+
      '<text x="'+(x+w-13)+'" y="'+(y+h-14)+'" text-anchor="end">100%, 100%</text>':''
    return '<g class="tpPosition">'+guides+labels+
      '<path class="tpThreshold" d="M'+(u-8)+' '+v+'h16M'+u+' '+(v-8)+'v16"/></g>'
  }
  // Display the actual path in pad units. Keep the handle reachable if the
  // chosen distance extends beyond the available straight-line travel.
  function swipe({box,origin,direction,distance,height,free,idle,ports,hot}){
    const [left,top,w,h]=box,[x,y]=origin
    const rad=direction*Math.PI/4,dx=Math.sin(rad),dy=-Math.cos(rad)
    const at=n=>[x+dx*n,y+dy*n]
    const edge=(p,d,lo,len)=>Math.abs(d)<1e-8?Infinity:((d>0?lo+len:lo)-p)/d
    const limit=Math.max(0,Math.min(edge(x,dx,left,w),edge(y,dy,top,h)))
    const radius=height*distance/100,short=radius>limit+.001
    const [tx,ty]=at(radius)
    // Fit the physical surface and real endpoint at the same scale. Keep
    // the label and drag target at their normal screen size when zoomed out.
    const x0=Math.min(0,tx-38),y0=Math.min(0,ty-30)
    const width=Math.max(620,tx+38)-x0,extent=Math.max(370,ty+30)-y0
    const viewBox=[x0,y0,width,extent].join(' ')
    const scale=Math.max(width/620,extent/370)
    const tip='translate('+tx+' '+ty+') scale('+scale+')'
    const arrow=(cx,cy,angle)=>'<path transform="translate('+cx+' '+cy+') rotate('+angle+')" d="M-7 6L0 -2L7 6"/>'
    let art='<g class="tpSwipe">'
    if(idle&&!free)for(const p of ports){
      if(p.direction===direction)continue
      const a=p.direction*Math.PI/4,span=Math.min(45,Math.min(w,h)*.25)
      const u=x+Math.sin(a)*span,v=y-Math.cos(a)*span
      if(u<left+10||v<top+10||u>left+w-10||v>top+h-10||span<24)continue
      art+='<g class="tpPick" data-pick="'+escapeText(p.id)+'" opacity="'+(p.bound?1:.48)+'">'+arrow(u,v,p.direction*45)+
        '<rect x="'+(u-11)+'" y="'+(v-11)+'" width="22" height="22" fill="transparent" stroke="none"/></g>'
    }
    const edgePoint=at(Math.min(radius,limit))
    art+='<g class="tpMeasure'+(hot?' lit':'')+'"><path d="M'+origin+'L'+edgePoint+'"/>'
    if(short)art+='<path class="tpOverflow" d="M'+edgePoint+'L'+[tx,ty]+'" stroke-dasharray="7 5"/>'
    if(limit-radius>=23){
      const n=Math.min(radius+34,limit-7)
      art+=arrow(...at(n),direction*45)
    }
    art+='<path transform="'+tip+'" d="M'+[-dy*12,dx*12]+'L'+[dy*12,-dx*12]+'"/></g>'
    art+='<circle cx="'+x+'" cy="'+y+'" r="'+6*scale+'" fill="var(--face)"/>'
    if(idle){
      const horizontal=Math.abs(dx)>.8,side=tx<310?1:-1
      const baseline=horizontal?(ty<185?31:-19):5
      art+='<text class="tpMeasureLabel" transform="'+tip+'" x="'+(horizontal?0:side*21)+'" y="'+baseline+
        '" text-anchor="'+(horizontal?'middle':side===1?'start':'end')+'">'+distance+'%</text>'
    }
    art+='</g>'
    if(idle){
      art+='<g data-swipe="" style="cursor:move" transform="'+tip+'">'+
        '<rect x="-6" y="-6" width="12" height="12" fill="var(--signal)" stroke="var(--face)" stroke-width="2"/>'+
        '<rect x="-14" y="-14" width="28" height="28" fill="transparent"/></g>'
    }
    return {art,viewBox}
  }
  // Same three capture modes for all coordinate streams. Gestures own their landing instead.
  function outsideControls(o,{opts,note}){
    const modes={hold:'沿边界保持',continue:'继续跟随',stop:'停止响应'}
    const hints={
      hold:'滑出后，位置贴着区域边缘继续移动。',
      continue:o.type==='position'?'滑出后仍跟随手指，坐标可超出 0%–100%。':
        o.type==='stick'?'滑出后继续按手指位置计算方向和幅度。':'滑出后继续按手指的移动速度响应。',
      stop:M.restricted(o)?'滑出即停止，须抬手后在虚线内重新落指。':
        o.type==='stick'&&M.anyLanding(o)?'滑出即停止，滑回时以重新进入的位置为中心。':'滑出即停止，滑回区域后恢复。'
    }
    const value=o.outside||'hold'
    return '<section class="tpOutside">'+opts('outside','区域外',modes,value,'aoRoutes fiIndicatorChoice')+
      note(hints[value])+'</section>'
  }
  function originHelp(o){
    if(M.anyLanding(o))return '区域内任意落点都是本次的中心，无需设置起步范围。'
    if(M.restricted(o))return '须在虚线内落指，以落点为中心。滑入无效。'
    if(M.landingZone(o))return '虚线内以落点为中心，虚线外以区域中心为准。'
    return '中心固定在区域正中，离中心越远，摇杆推得越远。'
  }
  function originFields(o,{opts,slider,toggle,note},area){
    const any=M.anyLanding(o),custom=M.landingZone(o)
    const base=any?'any':'fixed'
    const origin=opts('origin','初始位置',{fixed:'区域中心',any:'任意落点'},base,'aoRoutes fiIndicatorChoice')
    const shape=opts('startZone','起步形状',{circle:'圆形',region:'椭圆'},
      custom?o.startZone||o.origin:area.landingShape||'circle','aoRoutes fiIndicatorChoice')
    const distance=(key,label,low,high,off=false)=>'<div class="tpTravel"'+(off?' inert':'')+'>'+
      slider(key,label,low,high)+'</div>'
    return '<section class="tpOrigin">'+
      origin+note(originHelp(o))+
      '<div class="tpLine tpStart"'+(any?' inert':'')+'>'+toggle('customStart','自定义起步范围',custom)+
        '<div'+(any||custom?'':' inert')+'>'+toggle('limitStart','首次必须在范围内',M.restricted(o))+'</div></div>'+
      '<div'+(custom?'':' inert')+'>'+shape+'</div>'+
      distance('zone','起步范围',o.zone===0?0:1,100,!custom)+'</section>'+
      '<section class="tpNeutral">'+distance('dead','静止区',0,90)+'</section>'+
      '<section class="tpTravelSettings">'+toggle('customReach','自定义推满距离',o.reach!=='edge')+
      distance('radius','推满距离',1,100,o.reach==='edge')+'</section>'
  }
  function vectorControls(o,mode,summary,controls,area){
    const {note,btn,choices}=controls
    const modes={whole:instrumentGlyph('xy')+'整体',eight:instrumentGlyph('eight')+'八向'}
    const tip={
      whole:'保留方向和幅度，适合映射到虚拟摇杆。',
      eight:'斜向同时触发两个方向，适合 WASD。',
      custom:'可在范围设置中查看各自的绑定。'
    }
    const mapping='<div class="tpVectorMapping">'+choices('vectorMode','映射方式',modes,mode,'tpMode')+
      summary+'<div class="tpVectorOptions">'+note(tip[mode])+btn('ranges','范围设置 ›','class="tpVectorLink"')+'</div></div>'
    // Existing velocity profiles keep working until their owner chooses to convert.
    if(o.type==='delta')return mapping+'<div class="tpVectorSetup">'+note('此区域沿用旧版滑动速度。改用偏移距离后，可设置摇杆的初始位置，已有绑定会保留。')+
      btn('convertVector','改用偏移距离','class="tpCommand"')+'</div>'+outsideControls(o,controls)
    return mapping+originFields(o,controls,area)+outsideControls(o,controls)
  }
  return {label,tab,captions,isolate,swipe,position,vectorControls,outsideControls}
})()
