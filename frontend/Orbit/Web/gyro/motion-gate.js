// The activation condition gates processing, never the raw sensor feed.
// Persist the selection per action, not the held keys or the toggle latch.
const motionGate=(()=>{
  const modes={hold:'按住启用',pause:'按住暂停',toggle:'按下切换'}
  let keys=[],names=new Map(),held=new Set(),latched=false,down=false,panel,syncMembers
  function config(){
    const {key,members,mode='hold',any=false}=rigState().activation||{}
    return {members:members??(key?[key]:[]),mode,any}
  }
  function matches({members,any},set){
    if(!members.length)return false
    return any?members.some(id=>set.has(id)):members.every(id=>set.has(id))
  }
  function enabled(){
    const c=config()
    if(!c.members.length)return true
    if(!matches(c,names))return false
    return c.mode==='toggle'?latched:c.mode==='pause'?!down:down
  }
  function paint(){
    if(!panel?.isConnected)return
    const c=config(),available=matches(c,names)
    const status=panel.querySelector('output')
    status.dataset.on=String(enabled())
    status.textContent=c.members.length&&!available?'控件不可用':enabled()?'已启用':'已暂停'
    for(const b of panel.querySelectorAll('[data-gate]')){
      b.disabled=!available
      b.setAttribute('aria-pressed',String(available&&c.mode===b.dataset.gate))
    }
  }
  function sync(){
    const c=config(),pressed=matches(c,held)
    if(!down&&pressed&&c.mode==='toggle')latched=!latched
    down=pressed
    paint()
  }
  function reset(){
    latched=false
    down=matches(config(),held)
    paint()
  }
  function refresh(){
    const c=config()
    const caption=c.members.map(id=>names.get(id)??('不可用 · '+id)).join(c.any?' / ':' + ')
    syncMembers(c.members,caption||'始终启用')
    paint()
  }
  function set(patch){
    const before=config(),next={...before,...patch}
    if(next.mode===before.mode&&next.any===before.any&&next.members===before.members)return
    checkpoint()
    rigState().activation=next
    reset();refresh();flush()
  }
  // Older multi-key presets remain active until the user changes the selection.
  function choose(id){
    const {members}=config()
    set({members:members.includes(id)?[]:[id],any:false})
  }
  function mount(body){
    panel=syncMembers=null
    if(rigState().selected!=='raw')return
    const target=body.querySelector('.six-axis-block')
    if(!target)return
    panel=document.createElement('section')
    panel.className='motionGate'
    panel.innerHTML='<div class="gateLabel"><b>陀螺仪启停</b><output></output></div>'+
      '<select class="members" aria-label="启停键"></select>'+
      '<div>'+Object.entries(modes).map(([id,label])=>'<button class="physical49" type="button" data-gate="'+id+'">'+label+'</button>').join('')+'</div>'
    target.prepend(panel)
    syncMembers=memberPicker(panel.querySelector('.members'),keys,choose)
    for(const b of panel.querySelectorAll('[data-gate]'))b.onclick=()=>set({mode:b.dataset.gate})
    refresh()
  }
  return {mount,reset,enabled,configure(list){
    keys=list
    names=new Map(list.map(k=>[k.id,k.name]))
  },sample(ids){held=new Set(ids);sync()}}
})()