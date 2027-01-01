// A keyboard layout owns the key sets. Each behaviour can choose its own
// direction assignment without changing the layout or the port identity.
const keyDirections=(()=>{
  const prefix='键盘 / 方向组:'
  const icons=['↑','→','↓','←'],labels=['上','右','下','左']
  const port=k=>'键盘 / '+k
  const physical=new Map(keyLayout.map(({name})=>[encodeURIComponent(name),name]))
  const ordered=keys=>keyLayout.map(k=>k.name).filter(k=>keys.includes(k))
  const displayOrder=[0,2,3,1] // up, down, left, right; stored clockwise
  function layoutDirections(selected){
    const points=keyLayout.filter(k=>selected.includes(k.name)).map(k=>({...k,x:k.x+k.w/2}))
    // Match a cross or a T by key centres, allowing the stagger of adjacent
    // rows. A row, a rectangle or an ambiguous shape has no implied direction.
    const matches=[]
    for(const up of points)for(const down of points){
      if(up.y>=down.y||Math.abs(up.x-down.x)>.75)continue
      const [left,right]=points.filter(p=>p!==up&&p!==down).sort((a,b)=>a.x-b.x)
      if(left.y!==right.y||left.x===right.x||left.y<up.y||left.y>down.y)continue
      const middle=(left.x+right.x)/2
      const centered=[up,down].every(p=>p.x>left.x&&p.x<right.x&&Math.abs(p.x-middle)<=.75)
      const sideways=left.y>up.y&&left.y<down.y&&[left,right].some(p=>
        Math.abs(p.x-up.x)<=.5&&Math.abs(p.x-down.x)<=.5)
      if(centered||sideways)matches.push([up,right,down,left].map(p=>p.name))
    }
    return matches.length===1?matches[0]:null
  }
  function makeId(selected){
    const sequence=layoutDirections(selected)||icons.map((_,i)=>selected[displayOrder.indexOf(i)])
    return prefix+sequence.map(encodeURIComponent).join(',')
  }
  function members(id){
    if(!id?.startsWith(prefix))return []
    const keys=id.slice(prefix.length).split(',').map(k=>physical.get(k))
    return keys.length===4&&keys.every(Boolean)&&new Set(keys).size===4?keys:[]
  }
  const isGroup=id=>members(id).length===4
  function name(id){
    const keys=ordered(members(id))
    if(icons.every(k=>keys.includes(k)))return '方向键'
    return keys.join(keys.every(k=>k.length===1)?'':' · ')
  }
  function assignment(id){
    const keys=members(id),saved=settingsFor('out',id).keyDirections
    return saved?.length===4&&keys.every(k=>saved.includes(k))?saved:keys
  }
  function description(id){
    const keys=assignment(id)
    return ordered(keys).map(k=>k+icons[keys.indexOf(k)]).join(' ')
  }
  function conflicts(a,b){
    const keys=members(a).map(port)
    return keys.includes(b)||members(b).some(k=>keys.includes(port(k)))
  }
  function visibleGroups(){
    // Existing bindings take priority over the physical layout in a different action.
    const ids=active().out,groups=ids.filter(isGroup)
    for(const id of layout().keyGroups||[]){
      if(isGroup(id)&&!ids.some(v=>conflicts(id,v))&&!groups.some(v=>conflicts(id,v)))groups.push(id)
    }
    return groups
  }
  function prepare(id){
    if(active().out.some(k=>conflicts(k,id)||conflicts(id,k))){
      layoutNotice('请先解除当前行为中重复的按键绑定')
      return false
    }
    return true
  }

  // Directions are decided by the input. In particular a linked pair of
  // overlapping sectors must stay two outputs even at a nonstandard angle.
  function directionMask(dir){
    const i=dir>>1
    return (1<<i)|(dir%2?1<<((i+1)%4):0)
  }
  function routeFor(id){
    const input=stickInput(id)
    if(!input)return
    const {specs,domain,read}=input
    const channels=specs.filter(s=>s.direction!=null)
    const regions=channels.length?channels:specs,active=new Set()
    function project(x,y){
      const {r,a}=input.point(x,y)
      let mask=0
      for(const spec of regions){
        const hit=stickSample(spec,r,a,domain,active.has(spec))
        if(!hit){active.delete(spec);continue}
        active.add(spec)
        const dir=hit.direction??Math.floor(stickTurn(a+22.5)/45)%8
        mask|=directionMask(dir)
      }
      return mask
    }
    return {project,read}
  }


  // Build the union of the four key cells. Cutting shared edges at each
  // row offset keeps the indent on staggered layouts without boxing in Q/E.
  function contour(caps){
    const boxes=caps.map(b=>{
      const x=parseFloat(b.style.left)-2,y=parseFloat(b.style.top)-1.5
      return [x,y,x+parseFloat(b.style.width)+4,y+42]
    })
    const cuts=i=>[...new Set(boxes.flatMap(r=>[r[i],r[i+2]]))].sort((a,b)=>a-b)
    const xs=cuts(0),ys=cuts(1),edges=new Map()
    function edge(a,b){
      if(!edges.delete(b+';'+a))edges.set(a+';'+b,[a,b])
    }
    for(const [l,t,r,b] of boxes){
      for(let i=xs.indexOf(l);xs[i]<r;i++){
        edge([xs[i],t],[xs[i+1],t]);edge([xs[i+1],b],[xs[i],b])
      }
      for(let i=ys.indexOf(t);ys[i]<b;i++){
        edge([r,ys[i]],[r,ys[i+1]]);edge([l,ys[i+1]],[l,ys[i]])
      }
    }
    let path=''
    while(edges.size){
      const [start]=edges.values().next().value
      let from=start
      path+='M'+start
      do{
        const [,end]=[...edges.values()].find(([v])=>String(v)===String(from))
        edges.delete(from+';'+end)
        path+='L'+end
        from=end
      }while(String(from)!==String(start))
      path+='Z'
    }
    return path
  }
  function outline(board,caps,style=''){
    const path=contour(caps)
    board.insertAdjacentHTML('beforeend','<svg aria-hidden="true" class="keyOutline '+style+'" viewBox="0 0 801 304"><path d="'+path+'"/><path d="'+path+'"/></svg>')
  }

  let bar,selection,keyboard,groups=[],monitors=[],routes=[],dpad=[],instrument
  const buttons=(node,keys)=>keys.map(k=>{
    const value=CSS.escape(port(k))
    return node.querySelector('[data-id="'+value+'"],[data-port="'+value+'"]')
  })
  function routesForAction(){
    routes=active().in.map(routeFor).filter(Boolean)
    dpad=icons.map((k,i)=>active().in.includes(k)?i:-1).filter(i=>i>=0)
  }
  function sample(axes,read){
    if(mode==='intro'||!instrument&&(!monitors.length||detail.open))return
    let mask=0
    for(const route of routes)mask|=route.project(...route.read(axes,read))
    for(const i of dpad)if(read(icons[i]))mask|=1<<i
    if(instrument){instrument.sample(mask);return}
    for(const caps of monitors)caps.forEach((b,i)=>b.classList.toggle('live',!!(mask&(1<<i))))
  }
  function drawGroups(board,ids,overview=false){
    board.querySelectorAll('.keyOutline').forEach(el=>el.remove())
    for(const id of ids){
      const caps=buttons(board,assignment(id))
      const bound=active().out.includes(id)
      if(overview&&board.closest('.closeup')&&!caps.some(b=>b.classList.contains('featured')))continue
      outline(board,caps,bound?'mapped':'')
      if(bound)monitors.push(caps)
    }
  }
  const icon='<svg aria-hidden="true" viewBox="0 0 19 13"><path fill="currentColor" d="M7 0h5v5H7zM0 7h5v5H0zM7 7h5v5H7zM14 7h5v5h-5z"/></svg>'
  function selectKeys(next){
    selection=next
    bar.classList.toggle('editing',!!next)
    const toggle=bar.querySelector('button')
    toggle.ariaPressed=String(!!next)
    toggle.innerHTML=icon+(next?.length===4?'完成组合':next?'选择按键　'+next.length+' / 4':'组合方向按键')
    for(const b of keyboard.querySelectorAll('.control'))b.classList.toggle('keyPreview',!!next?.includes(b.dataset.id.slice(5)))
    keyboard.querySelector('.keyOutline.draft')?.remove()
    if(next?.length)outline(keyboard,buttons(keyboard,next),'draft')
  }
  function toggleSelection(){
    if(!selection)return selectKeys([])
    if(selection.length!==4)return selectKeys(null)
    const id=makeId(selection)
    const existing=layout().keyGroups??=[]
    if(existing.some(v=>conflicts(id,v)))return layoutNotice('部分按键已在其他组合中，请先拆分')
    existing.push(id)
    save()
    render()
    layoutNotice('已组成 '+name(id)+'　·　'+mouseNames[mouseRoles().indexOf('tune')]+'调整方向')
  }
  function pick(id){
    const key=id.slice(5)
    if(selection.includes(key))return selectKeys(selection.filter(k=>k!==key))
    if([...groups,...(layout().keyGroups||[])].some(v=>members(v).includes(key)))return layoutNotice('该键已属于组合，请先拆分')
    if(active().out.includes(id))return layoutNotice('该键已单独绑定，请先解除绑定')
    if(selection.length===4)return layoutNotice('已选满四个键，再点已选键可移除')
    selectKeys([...selection,key])
  }
  function mount(panel){
    for(const caps of monitors)for(const b of caps)b.classList.remove('live')
    monitors=[]
    bar?.remove()
    if(selection)selectKeys(null)
    selection=bar=keyboard=null
    if(mode==='both'){
      const node=document.querySelector('#right .tkl')
      if(node)drawGroups(node,active().out.filter(isGroup),true)
    }else if(mode==='out'&&family==='键盘'){
      keyboard=panel.querySelector('.tkl')
      groups=visibleGroups()
      drawGroups(keyboard,groups)
      bar=document.createElement('div')
      bar.className='directionBar'
      bar.innerHTML='<button class="directionToggle" title="选择四个键帽，自动识别方向。无明显方向时按点击顺序分配上、下、左、右。Esc 取消"></button>'
      bar.firstChild.onclick=toggleSelection
      panel.append(bar)
      selectKeys(null)
    }
    if(monitors.length)routesForAction()
  }
  function splitMenu(b,id){
    const menu=document.createElement('div')
    menu.className='buildTools'
    const bound=active().out.includes(id)
    menu.innerHTML='<b>'+escapeText(name(id))+'</b><button data-command="split">'+(bound?'解除当前绑定并拆分':'拆分组合')+'</button>'
    equipment.append(menu)
    positionMenu(menu,b)
    menu.lastChild.onclick=()=>{
      clearBuild()
      layout().keyGroups=(layout().keyGroups||[]).filter(k=>k!==id)
      if(bound)bind('out',id)
      else{save();render()}
    }
  }
  function shortcut(id,role='bind'){
    if(!keyboard||!id.startsWith('键盘 / '))return false
    if(selection){pick(id);return true}
    const group=groups.find(v=>members(v).includes(id.slice(5)))
    if(!group)return false
    const b=buttons(keyboard,[id.slice(5)])[0]
    if(role==='bind')bind('out',group)
    else if(role==='edit')splitMenu(b,group)
    else{
      const caps=buttons(keyboard,members(group))
      keyboard.querySelectorAll('.keyOutline')[groups.indexOf(group)]?.classList.add('focusGroup')
      for(const cap of caps)cap.classList.remove('live')
      const bounds=()=>{
        const rects=caps.map(k=>k.getBoundingClientRect())
        const left=Math.min(...rects.map(r=>r.left)),top=Math.min(...rects.map(r=>r.top))
        return new DOMRect(left,top,Math.max(...rects.map(r=>r.right))-left,Math.max(...rects.map(r=>r.bottom))-top)
      }
      inspect(b,{id:group,caps,bounds})
    }
    return true
  }
  document.addEventListener('keydown',e=>{
    if(selection&&e.key==='Escape'&&!document.querySelector('dialog[open]')){
      e.preventDefault();e.stopPropagation();selectKeys(null)
    }
  },true)
  // The same bidirectional controls, camera and behaviour strip as single-key output.
  function setup({id}){
    detail.classList.add('depthFocus','gyroFocus','buttonFocus','portFocus','directionFocus')
    detail.setAttribute('aria-label','组合方向按键 · '+name(id))
    detail.innerHTML=`<div class="gyroDesk"><button id="bind"></button>
      <div class="gyroActions"><span>组合方向按键 · ${escapeText(name(id))}</span><button id="back">返回　Esc</button></div>
      <section class="buttonRig groupRig">
        <div class="keyScope">
          <div class="keyReadout"><h3>方向预览</h3><strong></strong></div>
          <div class="directionScreen"><div class="directionKeys">
            ${icons.map((_,i)=>'<button class="testCap" data-dir="'+i+'"><span class="capBed"><span class="sampleCap"><i aria-hidden="true"></i><b></b></span></span></button>').join('')}
          </div></div>
          <div class="keyFoot"><span role="status">按住预览键或左侧键帽，查看对应输出</span></div>
        </div>
        <div class="assignPanel">
          <h3>方向分配</h3><div class="keySlots"></div>
          <p>选择已占用的方向，两个按键会互换。</p>
          <button class="resetKeys">↶　恢复默认方向</button>
        </div>
      </section></div><button id="press" aria-label="按住组合中的键帽测试输出"></button>`
  }
  function connect({id,caps,bounds},press,exit){
    const proxy={closest:s=>caps[0].closest(s),getBoundingClientRect:bounds}
    const {detachFocus}=positionFocus(proxy,press,250)
    const dismiss=dismissOnBlank(detail,()=>exit())
    const get=s=>detail.querySelector(s)
    const slotBox=get('.keySlots')
    const tests=[...detail.querySelectorAll('.testCap')]
    const capFor=new Map(caps.map(b=>[b.dataset.id.slice(5),b]))
    const output=get('.keyReadout strong'),link=get('#bind')
    const held=new Map()
    let map,mask=0
    function light(bits){
      if(mask===bits)return
      mask=bits
      for(const [i,b] of tests.entries()){
        const hit=!!(mask&(1<<i))
        b.querySelector('.sampleCap').classList.toggle('pushed',hit)
        capFor.get(map[i]).classList.toggle('live',hit)
        slotBox.children[displayOrder.indexOf(i)].classList.toggle('lit',hit)
      }
      output.textContent=map.filter((_,i)=>mask&(1<<i)).join(' + ')
    }
    instrument={sample(bits){if(!held.size)light(bits)}}
    function paint(){
      release()
      map=assignment(id)
      tests.forEach((b,i)=>{
        const label=b.querySelector('b')
        label.textContent=map[i]
        label.style.fontSize=(map[i].length<=2?30:map[i].length<=4?22:16)+'px'
        b.setAttribute('aria-label','测试'+labels[i]+'方向 · '+map[i])
        slotBox.children[displayOrder.indexOf(i)].querySelector('select').value=map[i]
      })
    }
    function change(keys){
      rememberSettings('out',id,{...settingsFor('out',id),keyDirections:keys})
      save()
      paint()
    }
    for(const i of displayOrder){
      const icon=icons[i]
      const row=document.createElement('label')
      row.innerHTML='<span>'+icon+'</span>'+labels[i]
      const field=document.createElement('select')
      field.setAttribute('aria-label',labels[i]+'方向按键')
      for(const k of ordered(members(id)))field.add(new Option(layout().outputLabels?.[port(k)]||k,k))
      field.onchange=()=>{
        const next=map.slice(),j=map.indexOf(field.value)
        next[j]=map[i]
        next[i]=field.value
        change(next)
      }
      field.onkeydown=e=>{if(e.key.startsWith('Arrow'))e.stopPropagation()}
      row.append(field)
      slotBox.append(row)
    }
    // A manual test addresses the output key directly, regardless of input type.
    function updateHeld(){
      let bits=0
      for(const dir of held.values())bits|=1<<dir
      light(bits)
    }
    function release(){
      held.clear()
      light(0)
    }
    function stop(token){
      if(held.delete(token))updateHeld()
    }
    function test(target,dir){
      target.onpointerdown=e=>{
        if(e.button!==0)return
        const index=dir??map.findIndex(key=>{
          const r=capFor.get(key).getBoundingClientRect()
          return e.clientX>=r.left&&e.clientX<=r.right&&e.clientY>=r.top&&e.clientY<=r.bottom
        })
        if(index<0)return
        target.setPointerCapture(e.pointerId)
        held.set(e.pointerId,index)
        updateHeld()
      }
      target.onlostpointercapture=e=>stop(e.pointerId)
      if(dir==null)return
      target.onkeydown=e=>{
        if(![' ','Enter'].includes(e.key))return
        e.preventDefault()
        held.set(target,dir)
        updateHeld()
      }
      target.onkeyup=e=>{if([' ','Enter'].includes(e.key))stop(target)}
      target.onblur=()=>stop(target)
    }
    test(press)
    tests.forEach(test)
    window.addEventListener('blur',release)
    get('.resetKeys').onclick=()=>change(members(id))
    setupStrip()
    get('#back').onclick=()=>exit()
    press.onwheel=link.onwheel=e=>{if(!e.buttons&&!e.ctrlKey&&!e.metaKey)wheel.onwheel(e)}
    link.onclick=()=>bind('out',id)
    detail.refreshAction=()=>{
      routesForAction()
      const bound=active().out.includes(id)
      link.ariaPressed=String(bound)
      link.textContent=(bound?'解除绑定':'绑定到')+'「'+db.names[current]+'」'
      const conflict=active().out.some(v=>v!==id&&conflicts(id,v))
      link.disabled=conflict
      if(conflict)link.textContent='请先解除重复按键'
      refreshKeys(equipment,'out')
      drawStrip()
      paint()
    }
    detail.onclose=()=>{
      window.removeEventListener('blur',release)
      instrument=null
      dismiss();detachFocus()
      delete detail.refreshAction
      detail.classList.remove('depthFocus','gyroFocus','buttonFocus','portFocus','directionFocus')
      detail.replaceChildren()
    }
    detail.refreshAction()
    detail.focus({preventScroll:true})
  }
  return {mount,sample,shortcut,prepare,isGroup,name,description,setup,connect,ports:id=>members(id).map(port)}
})()
