// Keep a system dropdown in older WebViews. The enhanced picker adds shortcuts
// to the same optgroups; jumping to a section never changes the selected input.
function memberPicker(select,items,change){
  const rich=CSS.supports('appearance:base-select')
  const placeholder=new Option('','',true,true)
  placeholder.hidden=true
  const jump=document.createElement('nav')
  jump.className='memberJumps'
  jump.setAttribute('aria-label','快速选择')
  select.onchange=()=>{
    const id=select.value
    select.selectedIndex=0
    if(id)change(id)
  }
  let last
  return function sync(members,caption,removeId=members[0]){
    if(placeholder.textContent!==caption)placeholder.textContent=caption
    select.title=caption==='＋'?'添加组合成员':caption
    const stamp=JSON.stringify([members,removeId])
    if(stamp===last)return
    last=stamp
    select.replaceChildren(placeholder)
    if(removeId){
      const remove=new Option('删除',removeId)
      remove.className='removeMember'
      select.add(remove)
    }
    jump.replaceChildren()
    if(rich)select.append(jump)
    const groups=new Map()
    for(const {type,subtype,name,id,hidden} of items){
      if(hidden||members.includes(id))continue
      const heading=subtype?type+' · '+subtype:type
      let group=groups.get(heading)
      if(!group){
        group=document.createElement('optgroup')
        group.label=heading
        select.append(group)
        groups.set(heading,group)
        if(rich){
          const button=document.createElement('button')
          button.type='button'
          const ambiguous=subtype&&items.some(k=>k.subtype===subtype&&k.type!==type&&!members.includes(k.id))
          button.textContent=ambiguous?heading:subtype||type
          button.title=heading
          button.setAttribute('aria-label',heading)
          button.onclick=e=>{
            e.preventDefault()
            e.stopPropagation()
            group.style.scrollMarginTop=jump.offsetHeight+'px'
            group.scrollIntoView({block:'start',inline:'nearest'})
          }
          jump.append(button)
        }
      }
      group.append(new Option(name,id))
    }
    select.selectedIndex=0
  }
}
// Buttons and touch gestures own different settings, but edit the same ordered member list.
const chordOptions={
  any:[[false,'全部激活'],[true,'任意激活']],
  order:[['held','同时激活'],['unordered','限时组合'],['ordered','主键先按']]
}
function chordControls(settings={}){
  const group=(key,label)=>'<div class="keyGroup fiIndicatorChoice" role="group" data-option="'+key+'" aria-label="'+label+'">'+
    chordOptions[key].map(([value,text])=>'<button type="button" data-cmd="set" data-key="'+key+
      '" data-value="'+value+'" aria-pressed="'+(settings[key]===value)+'">'+text+'</button>').join('')+'</div>'
  return '<div class="chordLine"><h3>组合成员</h3>'+
    '<select class="members addMember" aria-label="添加组合成员"></select>'+
    '<div class="chordKeys"></div>'+group('any','组合成员激活条件')+'</div>'+
    '<div class="keyOption"><h3>触发顺序</h3>'+group('order','触发顺序')+'</div>'
}
function chordMemberEditor(line,candidates,commit){
  const add=line.querySelector('.addMember'),keys=line.querySelector('.chordKeys')
  const syncAdd=memberPicker(add,candidates,value=>edit(value))
  let stamp,selected=[]
  function edit(value,previous){
    const next=previous==null?[...selected,value]:previous===value?
      selected.filter(id=>id!==value):selected.map(id=>id===previous?value:id)
    commit(next)
    if(previous==null)keys.scrollTop=keys.scrollHeight
  }
  return function sync(members){
    const signature=JSON.stringify(members)
    if(signature===stamp)return
    stamp=signature
    selected=[...members]
    keys.replaceChildren()
    for(const member of selected){
      const field=document.createElement('select')
      field.className='members memberSlot'
      field.setAttribute('aria-label','组合成员 '+partLabel(member))
      memberPicker(field,candidates,value=>edit(value,member))(selected,partLabel(member),member)
      keys.append(field)
    }
    syncAdd(selected,'＋',null)
    add.disabled=candidates.every(item=>item.hidden||selected.includes(item.id))
  }
}
