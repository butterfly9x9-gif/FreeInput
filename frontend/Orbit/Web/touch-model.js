// The surface is in percentages. Only the focus renderer knows about pixels.
// A profile owns its geometry. Behavior memory only gets a copy of the rows it uses.
const touchModel=(()=>{
  const names={contact:'触摸',click:'按压',swipe:'滑动手势',delta:'相对移动',stick:'区域摇杆',position:'绝对位置'}
  const types={contact:names.contact,click:names.click,stick:names.stick,delta:names.delta,position:names.position,swipe:names.swipe}
  const isButton=o=>o.type==='contact'||o.type==='click'
  // Layout parameters live on the area. A behavior only stores the shared
  // parameters plus its own direction or stick range, never the other owners.
  const isVector=o=>o.type==='stick'||o.type==='delta'
  const domain={start:0,span:360}
  function ports({input}){
    if(isButton(input))return buttonRows.map(t=>input.gestures[t])
    if(!input.slots)return [input]
    const {slots,...shared}=input
    return slots.map(slot=>({...shared,...slot}))
  }
  function endpoint(z,o){
    if(o.type!==z.input.type)return null
    if(isButton(o))return z.input.gestures[o.trigger||'按下']
    if(!z.input.slots)return z.input
    return ports(z).find(row=>o.type==='swipe'?row.direction===o.direction:
      row.id===o.id||(!o.range||o.range.kind==='whole')&&row.range.kind==='whole')
  }
  function splitInput(o){
    if(o.slots||!isVector(o)&&o.type!=='swipe')return o
    const {id,direction=0,range,...shared}=o
    if(isVector(o))return {...shared,slots:[{id,range:range||stickSpec('whole',domain)}]}
    const modes=shared.ways||'4'
    const dirs=modes==='free'?[direction]:modes==='4'?[0,2,4,6]:directions.map((_,i)=>i)
    return {...shared,ways:modes,slots:dirs.map(d=>({id:d===direction?id:uid(),direction:d}))}
  }
  function setWays(input,ways,taken){
    const slots=splitInput({...input,slots:null,ways,id:uid()}).slots
    if(input.slots.some(v=>taken(v.id)&&!slots.some(r=>r.direction===v.direction)))return false
    input.slots=slots.map(v=>input.slots.find(r=>r.direction===v.direction)||v)
    input.ways=ways
    return true
  }
  function addRanges(input,kind){
    const specs=['four','eight'].includes(kind)?stickPreset(kind,domain):[stickSpec(kind,domain)]
    // Physical-stick presets include a second activation threshold. A touch
    // vector already has its own neutral radius or movement guard.
    const added=specs.map(range=>({id:uid(),range:{...range,lo:0,hi:100}}))
    input.slots.push(...added)
    return added[0].id
  }
  function vectorMode(input){
    const slots=input.slots
    if(slots.length===1&&slots[0].range.kind==='whole')return 'whole'
    const batch=slots[0]?.range.batch
    return batch&&slots.length===4&&slots.every(({range:r})=>r.batch===batch&&r.preset==='eight'&&r.linked)
      ?'eight':'custom'
  }
  // Replacing a complete mapping is lossless only when every direction
  // belongs to the same action (or all are free). Never merge partial owners.
  function vectorPreset(area,kind,ownerOf){
    const {input,alternateRanges}=area
    const owners=new Set(input.slots.map(v=>ownerOf(v.id)))
    if(owners.size!==1)return null
    // Keep the inactive layout on the board, never in a behavior's snapshot.
    const previous=vectorMode(input)==='custom'?null:input.slots
    const slots=previous&&alternateRanges&&vectorMode({slots:alternateRanges})===kind?alternateRanges:[]
    if(!slots.length)addRanges({slots},kind)
    return {slots,owner:[...owners][0],previous}
  }
  // Only the centre mode owns a landing range. The inactive choice stays on
  // the area, outside the shared operation and each behavior's saved slots.
  const isShape=value=>value==='circle'||value==='region'
  const anyLanding=o=>o.origin==='any'||o.origin==null
  const restricted=o=>o.type==='stick'&&!anyLanding(o)&&isShape(o.startZone)
  const landingZone=o=>o.type==='stick'&&(isShape(o.origin)||restricted(o))
  function setOrigin(area,mode){
    const o=area.input
    if(o.type!=='stick'||anyLanding(o)===(mode==='any'))return
    if(mode==='any'){
      if(landingZone(o)){
        area.landingShape=o.startZone||o.origin
        area.centerStart={strict:restricted(o)}
      }else delete area.centerStart
      o.origin='any'
      delete o.startZone
    }else{
      // A legacy any + startZone has no active gate. Recover the stored
      // shape only when switching back to the centre mode.
      const previous=area.centerStart
      o.origin=previous?area.landingShape:isShape(o.startZone)?o.startZone:'fixed'
      if(previous?.strict)o.startZone=o.origin
      delete area.centerStart
    }
    delete area.defaultOrigin
  }
  function setLandingRange(area,enabled){
    const o=area.input
    if(o.type!=='stick'||anyLanding(o)||landingZone(o)===enabled)return
    if(enabled){
      o.origin=area.landingShape||'circle'
      o.zone=clamp(o.zone??40,1,100)
    }else{
      area.landingShape=o.startZone||o.origin
      o.origin='fixed'
      delete o.startZone
    }
    delete area.defaultOrigin
  }
  function setLandingShape(o,shape){
    if(!landingZone(o)||!isShape(shape))return
    if(restricted(o))o.startZone=shape
    o.origin=shape
  }
  function restrictStart(o,enabled){
    if(!landingZone(o))return
    o.origin=o.startZone||o.origin
    if(enabled)o.startZone=o.origin
    else delete o.startZone
  }
  function landingAxes(z,o,aspect){
    const circle=(o.startZone||o.origin)==='circle'
    const height=Math.min(z.w*aspect,z.h)
    return [(circle?height/aspect:z.w)*o.zone/200,(circle?height:z.h)*o.zone/200]
  }
  function inLanding(z,o,[x,y],aspect){
    const [rx,ry]=landingAxes(z,o,aspect)
    const dx=x-z.x-z.w/2,dy=y-z.y-z.h/2
    return rx>0&&ry>0?Math.hypot(dx/rx,dy/ry)<=1:dx===0&&dy===0
  }
  // Distance and speed share the same directional subscriptions, including
  // their IDs. Only the active basis belongs in an operation snapshot.
  function setVectorBasis(area,type){
    if(!isVector(area.input)||!isVector({type})||area.input.type===type)return
    const {slots,...settings}=area.input
    const alternate=area.alternateVector
    const next=alternate?.type===type?alternate:regionInput(type)
    const {id,...fields}=next
    area.input={...fields,slots}
    area.alternateVector=settings
  }
  function setTiming(group,exclusive){
    for(const row of Object.values(group))row.exclusive=exclusive
  }
  const occupied=(profile,id,except)=>Object.entries(profile.bindings).some(([i,b])=>
    +i!==except&&b.in.includes('触摸板')&&profile.params[i+'|in|触摸板']?.touchInput?.some(r=>r.op.id===id))
  const outputs={raw:'原生穿透',click:'实体按压',fixed:'固定触点',move:'连续触点'}
  const directions=['上','右上','右','右下','下','左下','左','左上']
  const uid=()=>crypto.randomUUID()
  const clamp=(x,min=0,max=100)=>Math.min(max,Math.max(min,x))
  const isPad=id=>id==='触摸板'||id?.endsWith(' / 触摸板')
  function regionInput(type){
    if(isButton({type})){
      const gestures=Object.fromEntries(buttonRows.map(trigger=>[trigger,{
        id:uid(),type,trigger,exclusive:false,hold:400,doubleMs:300,releaseMs:100,chordMs:80,order:'held',members:[],any:false
      }]))
      return {type,gestures}
    }
    const base={id:uid(),type}
    if(type==='swipe')return {...base,ways:'4',direction:0,distance:15,swipeMs:300,continuous:false}
    if(type==='stick')return {...base,origin:'any',zone:40,reach:'radius',radius:32,dead:8,outside:'hold'}
    return {...base,outside:type==='delta'?'continue':'hold',span:'width',guard:0}
  }
  function zone(name,x=0,y=0,w=100,h=100){
    return {id:uid(),name,x,y,w,h,input:regionInput('contact')}
  }
  function nextName(zones){
    let n=1
    while(zones.some(a=>a.name==='区域 '+n))n++
    return '区域 '+n
  }
  // Retain IDs and operation settings from the previous fixed background layer.
  function migrateRegions(db){
    const names=new Map()
    const rows=settings=>Object.values(settings||{}).flatMap(p=>p?.touchInput||[])
    function update(items){
      for(const {area} of items){
        if(area.whole)area.name=names.get(area.id)||'区域 1'
        delete area.whole
      }
    }
    for(const profile of db.profiles){
      const board=profile.touchBoard
      for(const {op} of rows(profile.params))migrateSwipe(op)
      for(const z of board?.zones||[]){
        migrateSwipe(z.input)
        for(const o of z.ops||[])migrateSwipe(o)
      }
      if(!board||board.version>=3)continue
      if(board.version===2){
        // The previous single-region default was on, with no visible switch.
        if(board.zones.length<=1)board.overlap=false
        board.version=3
        continue
      }
      const items=rows(profile.params)
      const base=board.zones.find(a=>a.whole??(a.name==='整体'&&a.w===100&&a.h===100))
      if(base){
        const [o]=base.ops
        const unused=board.zones.length>1&&!items.some(r=>r.area.id===base.id)&&
          base.ops.length===1&&o.type==='contact'&&o.trigger==='按下'&&!o.exclusive
        if(unused)board.zones=board.zones.filter(a=>a!==base)
        else{
          base.name=nextName(board.zones)
          names.set(base.id,base.name)
          board.overlap=board.zones.length>1
        }
      }
      for(const a of board.zones)delete a.whole
      update(items)
      board.version=3
    }
    for(const h of Object.values(db.history))update(rows(h?.settings))
    const moved=new Map()
    for(const p of db.profiles){
      upgradeBoard(p,moved)
      const board=p.touchBoard
      if(!board||board.version>=6)continue
      for(const z of board.zones)z.input=splitInput(z.input)
      board.version=6
    }
    // Restore the new identity for old suggestions without changing their
    // stored geometry or timings in other profiles.
    for(const h of Object.values(db.history)){
      const saved=[...Object.values(h.settings||{}),...Object.values(h.variants||{}).flat()]
      for(const p of saved)for(const r of p?.touchInput||[]){
        migrateSwipe(r.op)
        const next=moved.get(r.op.id)
        if(next&&next.from===r.area.id)Object.assign(r.area,{id:next.id,name:next.name})
      }
    }
  }
  function upgradeBoard(p,moved){
    const board=p.touchBoard
    if(!board||board.version>=5)return
    const zones=[],old=board.zones,owners=new Map()
    for(const [i,b] of Object.entries(p.bindings)){
      if(!b.in.includes('触摸板'))continue
      for(const r of p.params[i+'|in|触摸板']?.touchInput||[]){
        if(!owners.has(r.op.id))owners.set(r.op.id,[])
        owners.get(r.op.id).push(r)
      }
    }
    for(const a of old){
      const {ops,input,...rect}=a
      if(input&&input.type!=='button'){zones.push(a);continue}
      const first=zones.length
      function allocate(type){
        const extra=zones.length>first
        const z={...rect,input:regionInput(type)}
        if(extra){z.id=uid();z.name=nextName([...old,...zones]);board.overlap=true}
        zones.push(z)
        return z
      }
      if(input){
        // Version 4 preallocated both signals even if one was never used.
        // Keep configured signals, but don't manufacture unused regions.
        for(const type of ['contact','click']){
          const group=input[type],defaults=regionInput(type).gestures
          const used=Object.values(group).some(o=>owners.has(o.id)||Object.entries(o).some(([k,v])=>
            k!=='id'&&JSON.stringify(v)!==JSON.stringify(defaults[o.trigger][k])))
          if(!used)continue
          const z=allocate(type)
          z.input.gestures=group
          for(const o of ports(z)){
            if(z.id!==a.id)moved.set(o.id,{from:a.id,id:z.id,name:z.name})
            for(const r of owners.get(o.id)||[])Object.assign(r,snapshot(z,o))
          }
        }
      }else{
        // Older boards stored an arbitrary list of operations.
        const used=new Set()
        for(const o of ops||[]){
          const matches=owners.get(o.id)||[null]
          matches.forEach((owner,i)=>{
            const z=isButton(o)&&zones.slice(first).find(v=>{
              const port=endpoint(v,o)
              return port&&!used.has(port)
            })||allocate(o.type)
            const port=endpoint(z,o)
            Object.assign(port,o,i?{id:uid()}:null)
            used.add(port)
            if(o.exclusive)setTiming(z.input.gestures,true)
            if(z.id!==a.id&&!i)moved.set(o.id,{from:a.id,id:z.id,name:z.name})
            if(owner)Object.assign(owner,snapshot(z,port))
          })
        }
      }
      if(zones.length===first)allocate('contact')
    }
    board.zones=zones
    board.version=5
  }
  function surface(){
    return profile().touchBoard??={version:6,zones:[zone('区域 1')],overlap:false,raw:false,flipX:false,flipY:false,angle:0}
  }
  const output=()=>({mode:'fixed',x:50,y:50,slot:'auto',move:'absolute',radius:40,repeat:false,latch:false,hz:8})
  // Adjacent regions share an edge, not a strip that fires both actions.
  const inSpan=(v,a,w)=>v>=a&&(v<a+w||v===100&&a+w===100)
  const contains=(z,[x,y])=>inSpan(x,z.x,z.w)&&inSpan(y,z.y,z.h)
  const overlap=(a,b)=>a.x<b.x+b.w&&b.x<a.x+a.w&&a.y<b.y+b.h&&b.y<a.y+a.h
  function title(o){
    if(!o)return '原生穿透'
    if(o.range)return names[o.type]+' · '+stickSummary([o.range])
    if(o.type==='swipe')return o.ways==='free'?'任意方向滑动':'向'+directions[o.direction]+'滑动'
    return names[o.type]+(o.trigger&&o.trigger!=='按下'?' · '+o.trigger:'')
  }
  const snapshot=(z,o)=>({area:{id:z.id,x:z.x,y:z.y,w:z.w,h:z.h,name:z.name},op:structuredClone(o)})
  function describe(side,p){
    if(side==='out'){
      const o=p.touchOutput||output()
      return outputs[o.mode]+(o.mode==='fixed'?' '+o.x+'%, '+o.y+'%':o.mode==='move'?' · '+{absolute:'绝对位置',relative:'相对移动',stick:'中心偏移'}[o.move]:'')
    }
    const items=p.touchInput
    const raw=profile().touchBoard?.raw
    if(p.passTouch&&(raw||!items?.length))return '原生穿透'+(raw===false?' · 已暂停':'')
    if(!items?.length)return '触摸'
    const {area,op}=items[0]
    const grouped=items.length===4&&items.every(v=>v.area.id===area.id&&v.op.range)&&
      vectorMode({slots:items.map(v=>v.op)})==='eight'
    const text=grouped?names[op.type]+' · 八向':title(op)+(items.length>1?' 等 '+items.length+' 项':'')
    return area.name+' · '+text+(raw?' · 已暂停':'')
  }
  function prepare(side,id,recall=false){
    const p=settingsFor(side,id)
    if(side==='out')p.touchOutput??=output()
    else {
      const newLayout=!profile().touchBoard
      const board=surface()
      const hasBindings=Object.values(profile().bindings).some(v=>v.in.includes(id))
      const raw=p.passTouch&&(!p.touchInput?.length||p.touchMode==='raw')
      if(p.passTouch&&Object.entries(profile().bindings).some(([i,b])=>+i!==current&&b.in.includes(id)&&profile().params[paramKey(side,id,i)]?.passTouch))return false
      if(!raw||p.touchInput?.length){
        if(!p.touchInput?.length){
          const z=board.zones.length===1?board.zones[0]:null
          if(!z||board.raw)return false
          const group=isVector(z.input)&&vectorMode(z.input)==='eight'
          if(z.input.slots&&z.input.slots.length!==1&&!group)return false
          p.touchInput=(group?ports(z):ports(z).slice(0,1)).map(o=>snapshot(z,o))
        }
        // Resolve the whole history entry before mutating the layout. Equal
        // rectangles are distinct when the player explicitly enabled overlap.
        const zones=newLayout?[]:[...board.zones],rows=[],restores=[]
        for(const {area,op} of p.touchInput){
          let z=zones.find(item=>item.id===area.id)
          if(!z&&!board.overlap)z=zones.find(item=>['x','y','w','h'].every(k=>item[k]===area[k]))
          if(!z){
            if(!board.overlap&&zones.some(b=>overlap(b,area)))return false
            z={...area,input:isButton(op)?regionInput(op.type):splitInput(structuredClone(op))}
            zones.push(z)
          }
          if(op.type==='swipe'&&z.input.ways!==(op.ways||'4'))return false
          if(isVector(op)&&z.input.type===op.type&&!endpoint(z,op)&&op.range){
            // History must not append a second mode to an existing one-action region.
            // A newly restored board still needs to collect all rows of its preset.
            if(board.zones.includes(z)&&vectorMode(z.input)!=='custom')return false
            const index=zones.indexOf(z)
            z=zones[index]=structuredClone(z)
            z.input.slots.push({id:op.id,range:structuredClone(op.range)})
          }
          // Browser-only preview. Desktop restoration is planned by the SDK.
          if(recall&&z.input.slots&&op.type===z.input.type){
            const owned=z.input.slots.some(s=>occupied(profile(),s.id,current))
            const {id:slot,direction,range,...common}=structuredClone(op)
            const {slots,...before}=z.input
            if(owned&&bindingHistory.stable(before)!==bindingHistory.stable(common))return false
            const index=zones.indexOf(z)
            z=zones[index]={...z,input:{...common,slots:structuredClone(slots)}}
            if(range){
              const target=z.input.slots.find(s=>s.id===slot)
              if(target)target.range=range
            }
          }
          const port=endpoint(z,op)
          if(!port||occupied(profile(),port.id,current)||rows.some(r=>r.port.id===port.id))return false
          if(!z.input.slots&&(recall||port.id!==op.id))restores.push({z,port,op})
          rows.push({z,port})
        }
        board.zones=zones
        for(const {z,port,op} of restores){
          Object.assign(port,structuredClone(op),{id:port.id})
          if(isButton(port)){
            const group=z.input.gestures
            const live=Object.values(group).find(v=>occupied(profile(),v.id,current))
            setTiming(group,live?live.exclusive:port.exclusive)
          }
        }
        p.touchInput=rows.map(({z,port})=>snapshot(z,port))
      }
      if(!hasBindings&&p.orientation)Object.assign(board,p.orientation)
      board.raw=!!raw
    }
    profile().params[paramKey(side,id)]=p
    return true
  }
  function orient([u,v],board){
    let x=board.flipX?100-u:u,y=board.flipY?100-v:v
    for(let i=0;i<board.angle;i+=90)[x,y]=[100-y,x]
    return [x,y]
  }
  function geometry(z,o,start,aspect){
    const center=[z.x+z.w/2,z.y+z.h/2]
    const useLanding=anyLanding(o)||landingZone(o)&&inLanding(z,o,start,aspect)
    const origin=useLanding?start:center
    const [u,v]=origin
    const left=(u-z.x)*aspect,right=(z.x+z.w-u)*aspect,top=v-z.y,bottom=z.y+z.h-v
    const edge=o.reach==='edge'
    const inner=edge?Math.max(0,Math.min(left,right,top,bottom)):o.radius
    const neutral=(o.shape===false?0:o.dead??8)*inner/100
    // Distances are in pad heights. All rays share the same neutral circle.
    function reach(dx,dy){
      if(!edge)return o.radius
      return Math.hypot(dx,dy)*Math.min(dx?Math.abs((dx>0?right:left)/dx):Infinity,
        dy?Math.abs((dy>0?bottom:top)/dy):Infinity)
    }
    return {origin,center,neutral,reach,useLanding}
  }
  // Gesture distances and velocities are expressed in pad heights. The
  // device aspect must be applied before quantizing the bearing.
  // Migrate once so editing the distance never changes the time limit.
  // Use the constant-speed crossing time, as in the native profile reader.
  function migrateSwipe(o){
    if(o?.type!=='swipe')return
    o.swipeMs??=o.speed>0?clamp(Math.round((o.distance??15)/(o.speed/100)**2),1,1000000):0
    o.continuous??=o.once===false
    delete o.once
    delete o.outside
    delete o.speed
  }
  function swipeVector(dx,dy,aspect,ways){
    const angle=(Math.atan2(dx*aspect,-dy)*180/Math.PI+360)%360
    const step=ways==='4'?2:1
    return {distance:Math.hypot(dx*aspect,dy),direction:Math.round(angle/(45*step))*step%8}
  }
  function swipeGuide(z,o,aspect){
    const free=o.ways==='free'
    const direction=free?(z.w*aspect>=z.h?2:4):o.direction
    const a=direction*Math.PI/4,dx=Math.sin(a)/aspect,dy=-Math.cos(a)
    // Centre the measured segment, allowing the example to travel past the
    // threshold. Interior right/bottom edges belong to the next region.
    const edge=(v,d,lo,span)=>Math.abs(d)<1e-8?Infinity:
      ((d>0?lo+span-(lo+span<100 ? .005 : 0):lo)-v)/d
    const x=z.x+z.w/2,y=z.y+z.h/2
    const shift=Math.min(o.distance/2+4,edge(x,-dx,z.x,z.w),edge(y,-dy,z.y,z.h))
    const start=[x-dx*shift,y-dy*shift]
    const reach=b=>Math.min(edge(start[0],dx,b.x,b.w),edge(start[1],dy,b.y,b.h))
    const inside=reach(z),pad=reach({x:0,y:0,w:100,h:100})
    const length=Math.min(o.distance+12,pad)
    return {start,dx,dy,direction,length,beyondZone:o.distance>inside+1e-6,beyondPad:o.distance>pad+1e-6}
  }
  // Only the readout needs one representative finger. Keep all direction hits.
  function visitContacts(z,o,tracks,contacts,t,aspect,visit){
    for(const id of tracks.keys())if(!contacts.has(id))tracks.delete(id)
    for(const [id,pt] of contacts){
      if(!tracks.has(id))tracks.set(id,{id})
      const track=tracks.get(id)
      const result=sample(z,o,track,pt,t,aspect)
      if(result)visit(track,result)
    }
  }
  // Same per-region admission and ownership as core/touch/contact.cpp.
  // Waiting contacts keep their landing but do not contribute motion.
  function continuousFrame(z,o,tracks,contacts,t,aspect){
    let current,rejected=false
    for(const id of tracks.keys())if(!contacts.has(id))tracks.delete(id)
    for(const [id,pt] of contacts){
      const inside=contains(z,pt)
      let track=tracks.get(id)
      if(!track){
        if(!inside&&!restricted(o))continue
        track={id,start:pt,last:pt,started:t,t,beganInside:inside&&(!restricted(o)||inLanding(z,o,pt,aspect))}
        tracks.set(id,track)
      }
      if(!inside&&o.outside==='stop'){
        if(restricted(o))track.beganInside=false
        else tracks.delete(id)
        track.owner=false
        continue
      }
      if(!track.beganInside){rejected||=inside;continue}
      if(!current||track.owner||!current.owner&&(track.started<current.started||
          track.started===current.started&&id<current.id))current=track
    }
    if(!current)return {rejected}
    if(!current.owner){
      current.owner=true
      // Rebase on the clamped point in sample(), after the outside policy.
      current.reenter=o.type==='delta'||o.type==='stick'&&anyLanding(o)
    }
    return {current,value:sample(z,o,current,contacts.get(current.id),t,aspect),rejected:false}
  }
  function swipeFrame(z,o,tracks,contacts,t,aspect){
    const hits=new Set()
    let current
    visitContacts(z,o,tracks,contacts,t,aspect,(track,result)=>{
      if(result.hit)hits.add(result.direction)
      if(!track.done||result.hit)track.swipe=result
      if(!current||result.hit)current=track
    })
    return {current,hits}
  }
  // Each contact keeps its original landing until lift or an explicit re-entry.
  function sample(z,o,track,pt,t,aspect){
    if(o.type==='swipe'){
      // Re-basing a continuous stroke never changes its landing area.
      track.beganInside??=contains(z,pt)
      if(!track.beganInside)return null
    }else if(restricted(o)){
      track.beganInside??=contains(z,pt)&&inLanding(z,o,pt,aspect)
      if(!track.beganInside)return null
      if(!contains(z,pt)&&o.outside==='stop'){track.beganInside=false;return null}
    }
    if(o.type!=='swipe'&&!contains(z,pt)){
      if(o.outside==='stop'){track.reenter=true;return {label:'区域外 · 停止'}}
      if(o.outside!=='continue')pt=[clamp(pt[0],z.x,z.x+z.w),clamp(pt[1],z.y,z.y+z.h)]
    }
    if(!track.start||track.reenter)Object.assign(track,{start:pt,last:pt,t,started:t,reenter:false,open:false,done:false,result:null})
    const [u,v]=pt,[x,y]=track.start,dx=u-x,dy=v-y
    const vx=u-track.last[0],vy=v-track.last[1],dt=Math.max(1,t-track.t)
    track.last=pt;track.t=t
    const vec=(x,y)=>({x,y,label:'X '+Math.round(x)+'　Y '+Math.round(y)+' %'})
    if(o.type==='position')return vec((u-z.x)*100/z.w,(v-z.y)*100/z.h)
    if(o.type==='delta'){
      const span=o.span==='width'?z.w*aspect:z.h
      if(!track.open&&Math.hypot(dx*aspect,dy)<o.guard)return vec(0,0)
      track.open=true
      // One reference span per second is full travel. X/Y still show
      // the actual displacement represented by this report.
      const travel=Math.min(100,Math.hypot(vx*aspect,vy)*100000/(span*dt))
      const angle=stickTurn(Math.atan2(vx*aspect,-vy)*180/Math.PI)
      return {...vec(vx*aspect*100/span,vy*100/span),travel,angle}
    }
    if(o.type==='stick'){
      const {origin:[cx,cy],neutral,reach}=geometry(z,o,track.start,aspect)
      const ax=(u-cx)*aspect,ay=v-cy,len=Math.hypot(ax,ay)
      if(!len)return {...vec(0,0),travel:0,angle:0}
      const travel=100*clamp((len-neutral)/Math.max(1e-9,reach(ax,ay)-neutral),0,1)
      return {...vec(ax/len*travel,ay/len*travel),travel,angle:stickTurn(Math.atan2(ax,-ay)*180/Math.PI)}
    }
    if(o.type==='swipe'){
      const {distance,direction}=swipeVector(dx,dy,aspect,o.ways)
      const elapsed=t-track.started
      const expired=!!o.swipeMs&&(elapsed<0||elapsed>o.swipeMs)
      const matches=o.ways==='free'||(o.slots?o.slots.some(s=>s.direction===direction):o.direction===direction)
      const hit=!track.done&&matches&&distance>=o.distance&&!expired
      if(hit){
        if(o.continuous){track.start=pt;track.started=t}
        else track.done=true
        track.result=directions[direction]+' · 已触发'
      }
      const label=track.done||hit?track.result:expired?'已超时':distance<o.distance?Math.floor(distance)+' / '+o.distance+' %':'方向不符'
      return {hit,direction,distance,elapsed,expired,label}
    }
    return {label:'接触'}
  }
  // The first claimant keeps its contact until lift. Auto uses any free slot.
  function claim(slot,occupied=[]){
    const preferred={one:1,two:2}[slot]
    return [1,2].find(i=>(!preferred||i===preferred)&&!occupied.includes(i))
  }
  function point(o,[u,v],previous){
    let x=o.x,y=o.y
    if(o.mode==='move'){
      if(o.move==='absolute')return [u,v]
      if(o.move==='relative')return [clamp((previous?.[0]??x)+u),clamp((previous?.[1]??y)+v)]
      x+=(u-50)*o.radius/50;y+=(v-50)*o.radius/50
    }
    return [clamp(x),clamp(y)]
  }
  return {types,isButton,isVector,domain,splitInput,setVectorBasis,setWays,addRanges,vectorMode,vectorPreset,anyLanding,landingZone,restricted,landingAxes,setOrigin,setLandingRange,setLandingShape,restrictStart,continuousFrame,ports,occupied,setTiming,surface,zone,nextName,migrateRegions,regionInput,output,snapshot,describe,prepare,isPad,title,names,outputs,directions,contains,overlap,clamp,orient,geometry,swipeGuide,swipeVector,swipeFrame,sample,point,claim}
})()
