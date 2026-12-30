// Both entry points edit the same profile-scoped layer. The chip shows the
// editing context. Activating hardware never navigates the user's editor.
const layerUI=(()=>{
  const icon='<svg width="20" height="20" viewBox="0 0 20 20" aria-hidden="true" shape-rendering="crispEdges"><path fill="currentColor" d="M8 1h4v2h4v2h3v2h-3v2h-4v2H8V9H4V7H1V5h3V3h4zM1 9h3v2h4v2h4v-2h4V9h3v3h-3v2h-4v2H8v-2H4v-2H1zM1 14h3v2h4v2h4v-2h4v-2h3v2h-3v2h-4v2H8v-2H4v-2H1z"/></svg>'
  const gateName=l=>(l.mode==='toggle'?'切换':'按住')+' '+partLabel(l.port)+(analog(l.port)?' ≥ '+l.threshold+'%':'')
  const analog=id=>axisSource(id)&&!digitalTrigger(id)
  function choices(){
    const available=deviceLibrary.source()?.ports
    const fallback=inputKind()==='通用 HID'?[...hidKeys,...hidAxes]:
      [...triggerIds,'LB','RB',...faces,'L3','R3',...arrows,'View','Menu','M1',...backKeys,...stickAxes]
    const ports=new Set(available||fallback)
    if(!available&&mode==='in')for(const s of inputSources())if(['按键','单向轴','双向轴'].includes(s.type)&&!s.id.startsWith('group-'))ports.add(s.id)
    return [...ports].filter(k=>!['LS','RS','陀螺仪','触摸板'].includes(k))
  }
  let switching=false
  async function turn(button,step){
    if(switching||!layers.list().length)return
    switching=true
    try{
      const base=layers.base(),was=layers.id()
      const saved=behaviorLink?await behaviorLink.drain():await detail.flushGyro?.()
      if(saved===false)return mappingChip.notice('参数尚未保存，请重试',{})
      if(base!==layers.base()||was!==layers.id()||!button.isConnected)return
      layers.collect()
      const ids=['',...layers.list().map(l=>l.id)]
      layers.select(ids[(ids.indexOf(was)+step+ids.length)%ids.length])
      render()
    }finally{switching=false}
  }
  function installArrows(nav){
    for(const step of [-1,1]){
      const arrow=document.createElement('button')
      arrow.type='button'
      arrow.dataset.step=step
      arrow.ariaLabel=step<0?'上一个操作层':'下一个操作层'
      arrow.title=arrow.ariaLabel
      arrow.onclick=()=>turn(arrow,step)
      if(step<0)nav.prepend(arrow)
      else nav.append(arrow)
    }
  }
  function paint(){
    const selected=layers.current()
    for(const button of document.querySelectorAll('.fiLayerKey')){
      const title=selected?.name||'基础层'
      const nav=button.parentElement
      if(!nav.querySelector('[data-step]'))installArrows(nav)
      for(const arrow of nav.querySelectorAll('[data-step]'))arrow.disabled=!layers.list().length
      nav.dataset.custom=!!selected
      if(button.textContent!==title)button.innerHTML=icon+'<b>'+escapeText(title)+'</b>'
      button.title='管理操作层 · '+title+(selected?' · '+gateName(selected):' · 点击新建操作层')
      button.ariaLabel=button.title
      button.onclick=()=>open(button)
    }
  }
  function attach(){
    const host=detail.querySelector('.gyroDesk')
    if(!host)return
    host.insertAdjacentHTML('beforeend','<div class="fiLayerNav"><button type="button" class="fiLayerKey" aria-haspopup="dialog"></button></div>')
    paint()
  }
  async function open(button,draft=null){
    const base=layers.base()
    // Wait for the base's automatic binding choices before cloning its rows.
    const saved=behaviorLink?await behaviorLink.drain():await detail.flushGyro?.()
    if(saved===false)return mappingChip.notice('参数尚未保存，请重试',{})
    if(base!==layers.base()||!button.isConnected)return
    layers.collect()
    const selected=layers.current()
    const dialog=document.createElement('dialog')
    dialog.className='fiLayers'
    dialog.ariaLabel='操作层'
    document.body.append(dialog)
    const get=s=>dialog.querySelector(s)
    const click=(s,fn)=>{get(s).onclick=fn}
    function header(title){
      return '<header>'+icon+'<strong>'+title+'</strong><button type="button" data-close aria-label="关闭">×</button></header>'
    }
    function show(markup){
      dialog.innerHTML=markup
      click('[data-close]',()=>dialog.close())
      if(!dialog.open)dialog.showModal()
    }
    function apply(id,update){
      if(base!==layers.base())return dialog.close()
      const creating=id&&!layers.list().some(l=>l.id===id)
      update?.()
      layers.select(id)
      dialog.close()
      if(creating)return actionsView.selectNew(actionsView.addNumbered())
      if(update)save()
      render()
    }
    const action=db.actionIds[current]
    function list(){
      const all=layers.list()
      let html=header('管理操作层')+'<section class="layerList">'
      html+='<p>用左右箭头切换编辑层。游戏中按激活条件切层，同一输入的相同操作由上层接管，其他映射继续生效。</p>'
      for(const [i,l] of all.entries()){
        html+='<div><button data-edit="'+i+'" aria-label="编辑 '+escapeText(l.name)+'" data-current="'+(l===selected)+'"><i></i><b>'+escapeText(l.name)+'</b><small>'+escapeText(gateName(l))+'</small>编辑</button></div>'
      }
      html+='</section>'
      if(selected){
        const row=selected.rows[action],off=row?.in?.length===0&&row?.out?.length===0
        const state=active()
        const status=off?'本层已禁用':!row?(state.in.length||state.out.length?'沿用基础层':'本层未设置'):!state.in.length?'待补输入':!state.out.length?'待补输出':'本层已调整'
        html+='<aside><strong>'+escapeText(db.names[current])+'</strong><small>'+status+'</small>'+
          (row?'<button data-reset>恢复沿用</button>':'')+(!off&&(state.in.length||state.out.length)?'<button data-off>本层禁用</button>':'')+'</aside>'
      }
      html+='<footer><small>'+(all.length>1?'相同操作，上方优先':'基础层始终可用')+'</small><button data-add '+(all.length>=16?'disabled':'')+'>＋ 新建操作层</button></footer>'
      show(html)
      dialog.querySelectorAll('[data-edit]').forEach(b=>b.onclick=()=>form(all[+b.dataset.edit]))
      if(get('[data-reset]'))click('[data-reset]',()=>apply(selected.id,()=>layers.restore(action)))
      if(get('[data-off]'))click('[data-off]',()=>apply(selected.id,()=>layers.disable(action)))
      click('[data-add]',()=>form())
    }
    function form(initial){
      const all=draft?[...layers.list(),...draft.layers]:layers.list(),ports=choices()
      const port=initial?.port||(['LT','RT'].find(k=>ports.includes(k))||ports[0])
      const select=['扳机','按键','轴'].map((name,i)=>{
        const group=ports.filter(k=>(triggerIds.includes(k)?0:analog(k)?2:1)===i)
        return group.length?'<optgroup label="'+name+'">'+group.map(k=>'<option value="'+escapeText(k)+'">'+escapeText(partLabel(k))+'</option>').join('')+'</optgroup>':''
      }).join('')
      const fields=header(initial?'编辑操作层':'新建操作层')+
        '<form><label>名称<input maxlength="14" name="name" autocomplete="off" value="'+escapeText(initial?.name||'')+'"></label>'+
        '<label>激活控件<select name="port" required>'+select+'</select></label>'+
        '<label class="layerRange">触发行程<input type="range" name="threshold" min="1" max="100" value="'+(Number(initial?.threshold)||20)+'"><output></output></label>'+
        '<fieldset><legend>激活方式</legend><button type="button" data-kind="hold">按住生效</button><button type="button" data-kind="toggle">按下切换</button></fieldset>'+
        '<p></p>'+(initial&&all.length>1?'<label>优先顺序<select name="order">'+all.map((_,i)=>'<option value="'+i+'">第 '+(i+1)+' 位'+(!i?' · 最高':'')+'</option>').join('')+'</select></label>':'')+
        '<footer>'+(initial?'<button type="button" data-remove>删除</button>':'')+'<button type="button" data-back>取消</button><button type="submit">'+(initial?'完成':draft?'添加到按键表':'创建并编辑')+'</button></footer></form>'
      show(fields)
      const f=get('form'),c=f.elements
      c.port.value=port
      if(c.order)c.order.value=all.indexOf(initial)
      let kind=initial?.mode||'hold'
      function refresh(){
        const k=c.port.value
        const label=k?partLabel(k):'请选择控件'
        c.name.placeholder=(kind==='hold'?'按住 ':'切换 ')+label
        get('.layerRange').hidden=!k||!analog(k)
        get('output').textContent=c.threshold.value+'%'
        c.threshold.style.setProperty('--depth',c.threshold.value+'%')
        for(const b of dialog.querySelectorAll('[data-kind]'))b.ariaPressed=String(b.dataset.kind===kind)
        get('p').textContent=(kind==='hold'?'松开即恢复。':'再按一次恢复。')+'激活控件仍可执行原来的映射。'
        c.name.setCustomValidity('')
      }
      c.port.onchange=c.threshold.oninput=refresh
      c.name.oninput=()=>c.name.setCustomValidity('')
      for(const b of dialog.querySelectorAll('[data-kind]'))b.onclick=()=>{kind=b.dataset.kind;refresh()}
      click('[data-back]',draft?()=>dialog.close():list)
      if(initial)click('[data-remove]',()=>{
        show(header('删除操作层')+'<p>删除「'+escapeText(initial.name)+'」和本层的调整？基础层会保留。</p><footer><button data-back>取消</button><button data-confirm>确认删除</button></footer>')
        click('[data-back]',list)
        click('[data-confirm]',()=>apply(initial===selected?null:selected?.id,()=>all.splice(all.indexOf(initial),1)))
      })
      refresh()
      f.onsubmit=e=>{
        e.preventDefault()
        const name=c.name.value.trim()||c.name.placeholder
        if(name==='基础层'||all.some(l=>l!==initial&&l.name===name)){
          c.name.setCustomValidity('请换一个名称');c.name.reportValidity();return
        }
        const layer={...initial,id:initial?.id||crypto.randomUUID(),name,mode:kind,port:c.port.value,threshold:+c.threshold.value,rows:initial?.rows||{}}
        if(draft){
          dialog.close()
          draft.add(layer)
          return
        }
        apply(layer.id,()=>{
          if(initial)all.splice(all.indexOf(initial),1)
          all.splice(c.order?+c.order.value:0,0,layer)
          base.behaviorLayers=all
        })
      }
    }
    dialog.onclose=()=>dialog.remove()
    dialog.onkeydown=e=>e.stopPropagation()
    dialog.onclick=e=>{if(e.target===dialog)dialog.close()}
    if(draft)form()
    else list()
  }
  return {paint,attach,createDraft:(button,layers,add)=>open(button,{layers,add})}
})()
