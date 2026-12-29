// The cut plane, exposed socket and channels all share the same local coordinates.
function cutDiagram(group,members){
  const stick=sticks.includes(group)||members.length===2, cross=group==='dpad'
  const shell=stick?'M0 -91A91 91 0 1 1 0 91A91 91 0 1 1 0 -91Z':
    cross?'M-28 -96H28L36 -88V-36H88L96 -28V28L88 36H36V88L28 96H-28L-36 88V36H-88L-96 28V-28L-88 -36H-36V-88Z':
    faceOutline(105,20)
  const locations=[[0,-58],[-58,0],[58,0],[0,58]]
  const name=id=>escapeText(displayName(id))
  const label=(id,y=0)=>'<text text-anchor="middle" dominant-baseline="central" stroke="none" fill="currentColor" y="'+y+'" font-size="'+(name(id).length>4?11:17)+'">'+name(id)+'</text>'
  const button=(id,fill)=>'<circle r="31" cy="4" fill="currentColor"/><circle r="31" fill="'+fill+'"/>'+label(id)
  const cover=stick?'<text y="11" text-anchor="middle" font-size="36" stroke="none" fill="currentColor">'+(sticks.includes(group)?group:'XY')+'</text>':
    locations.slice(0,members.length).map(([x,y],i)=>'<g transform="translate('+x+' '+y+')">'+(cross?'<path transform="rotate('+[0,-90,90,180][i]+')" d="M0 -13L14 10H-14Z" fill="currentColor"/>':button(members[i],'var(--face)'))+'</g>').join('')
  const layer=(clip)=>'<g clip-path="url(#'+clip+')"><path d="'+shell+'" transform="translate(0 9)" fill="var(--edge)"/><path d="'+shell+'" fill="'+(stick||cross?'var(--face)':'var(--socket)')+'"/>'+(stick?'<circle r="77" fill="none"/>':'')+'<g class="mark">'+cover+'</g></g>'
  const channels=members.map((id,i)=>{
    const [x,y]=sticks.includes(group)?[0,[-64,-6,60][i]]:stick?[0,i?36:-36]:locations[i]
    const fill=active().in.includes(id)?'var(--signal)':memory().in.includes(id)?'var(--memory)':'var(--face)'
    const rail='<path d="M-69 -22H69V26H-69Z" fill="currentColor"/><rect x="-69" y="-24" width="138" height="46" fill="'+fill+'"/>'+label(id,-8)+'<path d="M-52 10H52"/><rect x="-4" y="5" width="8" height="10" fill="var(--marker)"/>'
    const state=board()
    const compass=state.forms?.[id]?state.forms[id]==='compass':arrows.includes(id)&&!isRawChannel(id,state)
    const cap=compass?'<g transform="scale(1.9)" stroke-width="2" style="--key-face:'+fill+'">'+directionLayers(facingAngle(id,state))+'</g>':button(id,fill)
    return '<g class="channelPart" data-x="'+x+'" data-y="'+y+'">'+(stick&&i<2?rail:cap)+'</g>'
  }).join('')
  return `<svg viewBox="-160 -160 320 320" stroke="currentColor" stroke-width="3" font-family="Consolas,monospace" font-weight="bold">
    <defs><clipPath id="cutUpper"><path d="M-120 -125H120V-19L-120 19Z"/></clipPath>
    <clipPath id="cutLower"><path d="M-120 19L120 -19V125H-120Z"/></clipPath></defs>
    <g class="cutBottom">${layer('cutLower')}
      <g class="inside" transform="rotate(-9)">
        <ellipse rx="${cross?96:90}" ry="21" fill="var(--edge)"/>
        <ellipse rx="76" ry="15" fill="var(--ink)"/>
        <ellipse rx="55" ry="10" fill="none" stroke="var(--housing)"/>
        <ellipse rx="24" ry="6" fill="var(--marker)"/>
        <path stroke="var(--face)" stroke-width="5" d="M-66 0h8m116 0h8"/>
      </g>
    </g>
    <g class="cutTop">${layer('cutUpper')}
      <g class="rim" transform="rotate(-9)">
        <ellipse rx="${cross?96:90}" ry="9" fill="var(--housing)"/>
        <ellipse rx="68" ry="5" fill="var(--ink)"/>
        <path stroke="var(--marker)" stroke-width="4" d="M-38 0H-24M-13 0H13M24 0H38"/>
      </g>
    </g>
    <path class="cutLine" d="M-107 17L107 -17" pathLength="1" stroke="var(--signal)" stroke-width="5"/>
    ${channels}</svg>`
}
let separating=false
async function separate(group,change,source,custom){
  if(separating)return
  const members=custom||clusters[group]||parts().find(g=>g.id===group)?.members
  const open=(clusters[group]?board():layout()).open
  if(!members||matchMedia('(prefers-reduced-motion: reduce)').matches)return change()
  if(!custom&&open.includes(group))return unite(group,members,change)
  separating=true
  const stage=document.createElement('dialog')
  stage.id='cutaway'
  stage.setAttribute('aria-label','拆分控件')
  stage.oncancel=e=>e.preventDefault()
  stage.innerHTML=cutDiagram(group,members)
  document.body.append(stage)
  const start=source?.getBoundingClientRect()
  stage.showModal()
  const glass=stage.querySelector('svg'),box=glass.getBoundingClientRect()
  const motion=(el,frames,duration,delay=0)=>el.animate(frames,{duration,delay,fill:'both',easing:'cubic-bezier(.24,.75,.22,1)'}).finished
  const pieces=[...glass.querySelectorAll('.channelPart')]
  const at=(x,y,s=1)=>'translate('+x+'px,'+y+'px) scale('+s+')'
  try{
    const origin=start?at(start.left+start.width/2-innerWidth/2,start.top+start.height/2-innerHeight/2,Math.min(1,start.width/box.width*1.7)):at(0,0,.8)
    motion(glass,[{transform:origin,opacity:0},{transform:at(0,0),opacity:1}],230)
    motion(glass.querySelector('.cutLine'),[{strokeDasharray:'1',strokeDashoffset:1},{strokeDasharray:'1',strokeDashoffset:0,offset:.65},{opacity:0,strokeDashoffset:0}],280,160)
    const top=glass.querySelector('.cutTop'),bottom=glass.querySelector('.cutBottom')
    for(const mark of glass.querySelectorAll('.mark'))motion(mark,[{opacity:1},{opacity:0}],155,155)
    motion(glass.querySelector('.rim'),[{opacity:0},{opacity:1}],120,350)
    motion(top,[{transform:'none'},{transform:'translate(-12px,-113px) rotate(-7deg)'}],420,345)
    motion(bottom,[{transform:'none'},{transform:'translate(10px,121px) rotate(-2deg)'}],420,345)
    motion(glass.querySelector('.inside'),[{opacity:0},{opacity:1}],165,350)
    await Promise.all(pieces.map((el,i)=>motion(el,[{transform:at(6,42,.1),opacity:0},{transform:at(+el.dataset.x,+el.dataset.y),opacity:1}],320,565+27*i)))
    await new Promise(done=>setTimeout(done,110))
    change()
    const targets=[...document.querySelectorAll('#equipment [data-id]')]
    const unit=box.width/320
    await Promise.all(pieces.map((el,i)=>{
      const key=targets.find(k=>k.dataset.id===members[i])
      const r=key?.getBoundingClientRect()
      if(!r)return motion(el,[{opacity:1},{opacity:0}],290)
      return motion(el,[{transform:at(+el.dataset.x,+el.dataset.y),opacity:1},{transform:at((r.left+r.width/2-innerWidth/2)/unit,(r.top+r.height/2-innerHeight/2)/unit,r.width/unit/(sticks.includes(group)&&i<2?138:62)),opacity:0}],440)
    }).concat(motion(stage,[{opacity:1},{opacity:0}],350,95)))
  }finally{stage.close();stage.remove();separating=false}
}

async function unite(shape,members,change){
  if(separating)return
  if(matchMedia('(prefers-reduced-motion: reduce)').matches)return change()
  separating=true
  const stage=document.createElement('dialog')
  stage.id='cutaway'
  stage.ariaLabel='合并控件'
  stage.oncancel=e=>e.preventDefault()
  stage.innerHTML=cutDiagram(shape,members)
  document.body.append(stage)
  const rects=()=>[...equipment.querySelectorAll('[data-id]')].filter(k=>k.getBoundingClientRect().width)
  const from=rects()
  stage.showModal()
  try{
    const svg=stage.querySelector('svg'),unit=svg.getBoundingClientRect().width/320
    const move=(el,frames,duration,delay=0)=>el.animate(frames,{duration,delay,fill:'both',easing:'cubic-bezier(.32,0,.19,1)'}).finished
    const at=(x,y,s=1)=>'translate('+x+'px,'+y+'px) scale('+s+')'
    const top=svg.querySelector('.cutTop'),bottom=svg.querySelector('.cutBottom')
    svg.querySelector('.cutLine').style.display='none'
    for(const el of svg.querySelectorAll('.inside,.rim'))move(el,[{opacity:1},{opacity:0}],150,690)
    for(const el of svg.querySelectorAll('.mark'))move(el,[{opacity:0},{opacity:1}],140,810)
    for(const [el,transform] of [[top,'translate(-12px,-113px) rotate(-7deg)'],[bottom,'translate(10px,121px) rotate(-2deg)']])
      move(el,[{transform,opacity:0},{transform,opacity:1,offset:.24},{transform,offset:.66},{transform:'none'}],970)
    await Promise.all([...svg.querySelectorAll('.channelPart')].map((el,i)=>{
      const r=from.find(b=>b.dataset.id===members[i])?.getBoundingClientRect()
      const start=r?at((r.left+r.width/2-innerWidth/2)/unit,(r.top+r.height/2-innerHeight/2)/unit,.62):at(0,0,.5)
      const center=at(+el.dataset.x,+el.dataset.y)
      return move(el,[{transform:start,opacity:0},{transform:center,opacity:1,offset:.5},{transform:center,opacity:1,offset:.66},{transform:at(6,42,.1),opacity:0}],680,20*i)
    }))
    change()
    const targets=rects().filter(b=>b.dataset.id===shape||members.includes(b.dataset.id)).map(b=>b.getBoundingClientRect())
    const mid=axis=>targets.reduce((sum,r)=>sum+(axis?r.top+r.height/2:r.left+r.width/2),0)/Math.max(1,targets.length)
    await move(svg,[{transform:'none'},{transform:at(mid(0)-innerWidth/2,mid(1)-innerHeight/2,.45),opacity:0}],340,235)
  }finally{stage.close();stage.remove();separating=false}
}
