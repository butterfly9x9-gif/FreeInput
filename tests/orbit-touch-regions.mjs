import assert from 'node:assert/strict'
import {readFileSync} from 'node:fs'

const web=file=>readFileSync(new URL('../frontend/Orbit/Web/'+file,import.meta.url),'utf8')
const pad='触摸板',current=5
const paramKey=(side,id,i=current)=>i+'|'+side+'|'+id
const key=i=>paramKey('in',pad,i)
const area={id:'shared',name:'区域 1',x:0,y:0,w:100,h:100}
const ops=[
  {id:'a',type:'contact',trigger:'按下',exclusive:true},
  {id:'b',type:'contact',trigger:'长按',exclusive:true,hold:650},
  {id:'c',type:'click',trigger:'双击',doubleMs:240},
  {id:'d',type:'stick',origin:'fixed',radius:33}
]
const p={bindings:{},params:{},touchBoard:{version:3,raw:false,overlap:false,zones:[{...area,ops}]}}
const db={profiles:[p],history:{}}
for(const [i,op] of [...ops,ops[3]].entries()){
  p.bindings[i]={in:[pad],out:[]}
  p.params[key(i)]={touchInput:[{area:{...area},op:{...op}}]}
}
const profile=()=>p
const settingsFor=()=>structuredClone(p.params[key(current)])
const {M,stickSample}=eval(web('stick-regions.js')+'\n;'+web('button-focus.js')+'\n;'+web('touch-model.js')+'\n;({M:touchModel,stickSample})')
// Shared with the public ABI and streamed replay in sdk/mapping/tests/execution.py.
const samples=JSON.parse(readFileSync(new URL('../sdk/mapping/tests/contact-ownership.json',import.meta.url)))
for(const type of ['position','stick','delta']){
  const settings={type,origin:'any',guard:0,span:'width',radius:100,dead:0,outside:'stop'}
  for(const reverse of [false,true]){
    const tracks=new Map()
    for(const s of samples){
      const points=s.contacts.map(([x,id])=>[id,[x,50]])
      const contacts=new Map(reverse?points.reverse():points)
      const {current,value}=M.continuousFrame(area,settings,tracks,contacts,s.ms,16/9)
      assert.equal(current?.id,s.owner)
      if(!current)continue
      if(type==='position')assert.equal(value.x,s.position)
      if(type==='stick')assert.ok(Math.abs(value.x-s.stick*16/9)<1e-6)
      if(type==='delta')assert.ok(Math.abs(Math.sign(value.x)*value.travel/100-s.speed)<1e-6)
    }
  }
}
console.log('PASS: continuous touch report order, standby fingers, neutral handoff and ID reuse')
M.migrateRegions(db)
const [button,press,stick,copy]=p.touchBoard.zones
assert.equal(p.touchBoard.zones.length,4)
assert.equal(p.touchBoard.overlap,true)
assert.equal(button.input.type,'contact')
assert.equal(button.input.gestures['长按'].hold,650)
assert.equal(press.input.gestures['双击'].doubleMs,240)
assert.equal(stick.input.radius,33)
assert.notEqual(stick.id,copy.id)
assert.notEqual(M.ports(stick)[0].id,M.ports(copy)[0].id)
assert.ok(p.touchBoard.zones.every(z=>!('ops' in z)))
for(let i=0;i<5;i++){
  const {area,op}=p.params[key(i)].touchInput[0]
  const z=p.touchBoard.zones.find(a=>a.id===area.id)
  assert.deepEqual(M.ports(z).find(r=>r.id===op.id),op.type==='stick'?{...op,range:{kind:'whole',lo:0,hi:100}}:op)
}
const stable=structuredClone(db)
M.migrateRegions(db)
assert.deepEqual(db,stable)
p.params[key(current)]={touchInput:[{area,op:ops[3]}]}
assert.equal(M.prepare('in',pad),false,'history must not replace an existing type')
p.params[key(current)]={touchInput:[{area,op:ops[1]}]}
assert.equal(M.prepare('in',pad),false,'same gesture cannot acquire a second owner')
p.params[key(current)]={touchInput:[{area,op:{id:'h',type:'click',trigger:'长按',hold:850}}]}
assert.equal(M.prepare('in',pad),false,'a click cannot be restored into a contact region')
p.params[key(current)].touchInput[0].area=p.params[key(2)].touchInput[0].area
assert.equal(M.prepare('in',pad),true)
assert.equal(p.touchBoard.zones[1].input.gestures['长按'].hold,850)
assert.equal(button.input.gestures['长按'].hold,650)
console.log('PASS: touch area migration, gesture timing, overlap, ownership and history')

// A fresh profile has no manually chosen contact region to protect.
delete p.touchBoard
p.bindings={}
assert.equal(M.prepare('in',pad),true)
assert.equal(p.touchBoard.zones.length,1)
assert.equal(p.touchBoard.zones[0].input.type,'click')
assert.equal(p.touchBoard.zones[0].input.gestures['长按'].hold,850)

for(const signals of [[],['click'],['contact'],['contact','click']]){
  const input={type:'button',contact:M.regionInput('contact').gestures,click:M.regionInput('click').gestures}
  const profile={bindings:{},params:{},touchBoard:{version:4,overlap:false,zones:[{...area,input}]}}
  const h={settings:{},variants:{}}
  for(const [i,type] of signals.entries()){
    const op=input[type]['长按']
    op.hold=500+100*i
    profile.bindings[i]={in:[pad]}
    const settings=profile.params[key(i)]={touchInput:[{area:{...area},op:{...op}}]}
    h.settings[i]=structuredClone(settings)
    h.variants[i]=[structuredClone(settings)]
  }
  const old={profiles:[profile],history:{a:h}}
  M.migrateRegions(old)
  const board=profile.touchBoard
  assert.equal(board.version,6)
  assert.deepEqual(board.zones.map(z=>z.input.type),signals.length?signals:['contact'])
  assert.equal(board.overlap,signals.length>1)
  for(const [i] of signals.entries()){
    const row=profile.params[key(i)].touchInput[0]
    assert.equal(row.area.id,board.zones[i].id)
    assert.equal(row.op.hold,500+100*i)
    assert.deepEqual(row,h.settings[i].touchInput[0])
    assert.deepEqual(row,h.variants[i][0].touchInput[0])
  }
  const stable=structuredClone(old)
  M.migrateRegions(old)
  assert.deepEqual(old,stable)
}

const swipe=M.regionInput('swipe')
assert.equal(swipe.continuous,false)
assert.ok(!('outside' in swipe)&&!('once' in swipe))
let track={}
const step=(pt,t)=>M.sample(area,swipe,track,pt,t,1)
assert.equal(step([50,50],1).hit,false)
assert.equal(step([70,50],11).label,'方向不符')
assert.equal(step([50,30],21).hit,true)
assert.equal(step([50,20],31).hit,false)
track={} // Only lifting starts a new contact.
assert.equal(step([50,50],51).hit,false)
assert.equal(swipe.swipeMs,300)
assert.equal(step([50,30],1051).label,'已超时')
assert.equal(step([50,10],1061).hit,false)
track={}
step([50,50],1080)
assert.equal(step([50,35],1380).hit,true)
for(const aspect of [1,16/9,1920/942]){
  for(const ways of ['4','8','free']){
    for(let direction=0;direction<8;direction+=ways==='4'?2:1){
      const z={x:12,y:7,w:45,h:80}
      const op={...swipe,ways,direction}
      const {start,dx,dy,length}=M.swipeGuide(z,op,aspect)
      const end=[start[0]+dx*length,start[1]+dy*length]
      assert.ok(M.contains(z,start)&&M.contains(area,end))
      const t={}
      M.sample(z,op,t,start,0,aspect)
      const result=M.sample(z,op,t,end,10,aspect)
      assert.ok(result.hit)
      assert.ok(Math.abs(result.distance-length)<1e-6)
      if(ways!=='free')assert.equal(result.direction,direction)
    }
  }
}
// Convert both board and recalled operations once. After conversion the two
// controls are independent, including the unlimited setting.
const legacy=(speed,extra)=>({id:'a',type:'swipe',direction:0,ways:'4',speed,distance:15,...extra})
const old=legacy(50,{once:false,outside:'stop'}),unlimited=legacy(0,{once:true}),
  saved=legacy(25,{outside:'hold'}),variant=legacy(80,{swipeMs:0,continuous:true,once:true})
const settings=op=>({touchInput:[{area:{...area},op}]})
const profileData={profiles:[{touchBoard:{version:6,zones:[{...area,input:old}]},params:{a:settings(unlimited)}}],
  history:{x:{settings:{a:settings(saved)},variants:{a:[settings(variant)]}}}}
M.migrateRegions(profileData)
old.distance=65
M.migrateRegions(profileData)
assert.deepEqual([old,unlimited,saved,variant].map(o=>o.swipeMs),[60,0,240,0])
assert.deepEqual([old,unlimited,saved,variant].map(o=>o.continuous),[true,false,false,true])
assert.ok([old,unlimited,saved,variant].every(o=>!['speed','once','outside'].some(k=>k in o)))
const gate={...swipe,continuous:true,swipeMs:150},gateTrack={}
const move=(y,t)=>M.sample(area,gate,gateTrack,[50,y],t,1)
move(95,0)
assert.equal(move(80,150).hit,true)
assert.equal(move(65,300).hit,true)
assert.equal(move(60,449).hit,false)
assert.equal(move(45,451).expired,true)
assert.equal(move(40,452).hit,false)
const slow={}
M.sample(area,unlimited,slow,[50,80],0,1)
assert.equal(M.sample(area,unlimited,slow,[50,60],9000,1).hit,true)
const guide=M.swipeGuide(area,{...gate,distance:100},1.8)
assert.equal(guide.length,100)
assert.ok(M.swipeGuide({...area,h:30},{...gate,distance:60},1.8).length<60)
assert.equal(M.swipeVector(6,-10,1,'4').direction,0)
assert.equal(M.swipeVector(6,-10,1,'8').direction,1)

// Crossing is allowed in the owning region, never a fresh landing elsewhere.
const leftPad={...area,w:50},rightPad={...area,x:50,w:50}
const leftTracks=new Map(),rightTracks=new Map()
const leftSwipe=M.splitInput({...swipe,swipeMs:100})
const rightSwipe=M.splitInput({...leftSwipe,slots:null,continuous:true})
function report(t,points,first,second){
  const contacts=new Map(points)
  const a=M.swipeFrame(leftPad,leftSwipe,leftTracks,contacts,t,1)
  const b=M.swipeFrame(rightPad,rightSwipe,rightTracks,contacts,t,1)
  assert.deepEqual([...a.hits],first)
  assert.deepEqual([...b.hits],second)
}
report(0,[[7,[45,50]],[8,[50,50]]],[],[])
report(90,[[8,[30,50]],[7,[65,50]]],[2],[6])
report(100,[[8,[30,50]],[7,[65,50]]],[],[])
report(180,[[7,[45,50]],[8,[30,30]]],[],[0])
report(190,[[7,[15,50]]],[],[])
report(200,[],[],[])
assert.equal(leftTracks.size+rightTracks.size,0)
report(220,[[7,[60,50]]],[],[])
report(260,[[7,[39,50]]],[],[6])
report(361,[[7,[19,50]]],[],[])
report(400,[],[],[])
report(410,[[9,[45,40]],[10,[35,50]]],[],[])
report(480,[[9,[75,40]],[10,[35,70]]],[2,4],[])
const edgeGuide=M.swipeGuide({...area,y:50,h:5},swipe,1)
assert.ok(edgeGuide.beyondZone&&!edgeGuide.beyondPad&&edgeGuide.length>swipe.distance)
console.log('PASS: split contact and click, stored variants, swipe angles, deadlines, landing ownership and repeated strokes')

const swipeZone={...area,input:M.splitInput({...swipe,direction:2})}
assert.equal(M.ports(swipeZone).find(v=>v.direction===2).id,swipe.id)
assert.deepEqual(M.ports(swipeZone).map(v=>v.direction),[0,2,4,6])
assert.ok(M.setWays(swipeZone.input,'8',()=>false))
assert.equal(M.ports(swipeZone)[2].id,swipe.id)
const diagonal=M.ports(swipeZone)[1]
assert.equal(M.setWays(swipeZone.input,'4',k=>k===diagonal.id),false)
assert.equal(M.ports(swipeZone).length,8)
for(const type of ['stick','delta']){
  const z={...area,input:M.splitInput(M.regionInput(type))}
  M.addRanges(z.input,'eight')
  const slots=M.ports(z)
  assert.equal(new Set(slots.map(v=>v.id)).size,5)
  assert.equal(slots[0].range.kind,'whole')
  assert.ok(slots.every(v=>!('slots' in M.snapshot(z,v).op)))
  const track={}
  M.sample(z,z.input,track,[20,80],1,1)
  const result=M.sample(z,z.input,track,[60,40],30,1)
  assert.ok(result.x>0&&result.y<0)
  assert.equal(result.angle,45)
  assert.ok(result.travel>=30)
}
console.log('PASS: directional identity, occupied diagonals, shared touch ranges')

for(const type of ['stick','delta']){
  const z={...area,input:M.splitInput(M.regionInput(type))}
  assert.equal(M.vectorMode(z.input),'whole')
  const {slots,owner,previous}=M.vectorPreset(z,'eight',()=>0)
  assert.equal(owner,0)
  assert.equal(previous,z.input.slots)
  z.alternateRanges=previous
  z.input.slots=slots
  assert.equal(M.vectorMode(z.input),'eight')
  const rows=M.ports(z).map(v=>M.snapshot(z,v))
  assert.match(M.describe('in',{touchInput:rows}),/ · 八向/)
  assert.ok(rows.every(r=>!('alternateRanges' in r.op)&&r.op.range.lo===0&&r.op.range.hi===100))
  const hits=(r,a)=>slots.filter(v=>stickSample(v.range,r,a,M.domain)).map(v=>v.range.direction)
  assert.deepEqual(hits(0,0),[])
  assert.deepEqual(hits(1,0),[0])
  assert.deepEqual(hits(1,45),[0,2])
  assert.equal(M.vectorPreset(z,'whole',id=>id===slots[0].id?0:undefined),null)
  assert.equal(M.vectorPreset(z,'whole',id=>id===slots[0].id?1:0),null)
  assert.equal(M.vectorPreset(z,'whole',()=>0).slots,previous)
  slots[0].range.lo=12
  M.setVectorBasis(z,type==='stick'?'delta':'stick')
  assert.equal(z.input.slots[0].range.lo,12,'preserve stored limits')
  M.addRanges(z.input,'sector')
  assert.equal(M.vectorMode(z.input),'custom')
}
console.log('PASS: touch vector presets, no extra activation threshold and no merging partial owners')

const motion=M.regionInput('stick')
assert.ok(!('end' in motion)&&!('shape' in motion))
for(const [mode,point,expected] of [
  ['fixed',[25,20],[50,50]],['any',[25,20],[25,20]],
  ['circle',[55,50],[55,50]],['circle',[70,50],[50,50]],
  ['region',[65,50],[65,50]],['region',[75,50],[50,50]]
]){
  assert.deepEqual(M.geometry(area,{...motion,origin:mode},point,2).origin,expected)
}
const oldStick={...motion,dead:10,end:90,shape:true,radius:40}
const linear={}
M.sample(area,oldStick,linear,[50,50],0,2)
assert.equal(M.sample(area,oldStick,linear,[50,28],10,2).travel,50)
const edge={...oldStick,reach:'edge'}
const landing={}
M.sample(area,edge,landing,[50,20],0,2)
assert.equal(M.sample(area,edge,landing,[50,61],10,2).travel,50)
console.log('PASS: touch landing, physical neutral radius and linear travel')

{
  const z=M.zone('速度'),o=M.regionInput('delta'),track={}
  M.sample(z,o,track,[10,50],0,1)
  const slow=M.sample(z,o,track,[12.5,50],100,1)
  const fast=M.sample(z,o,track,[15,50],125,1)
  assert.equal(slow.x,fast.x)
  assert.equal(slow.travel,25)
  assert.equal(fast.travel,100)
  assert.equal(M.sample(z,o,track,[15,50],150,1).travel,0)
}

// Basis changes keep region membership but isolate mode-specific settings.
// A saved speed region must work without any saved distance settings.
{
  const z=M.zone('左侧')
  z.input=M.splitInput(M.regionInput('delta'))
  z.input.guard=13
  z.input.span='height'
  M.addRanges(z.input,'four')
  const original=structuredClone(z.input)
  M.setVectorBasis(z,'stick')
  assert.deepEqual(z.input.slots,original.slots)
  assert.equal(z.input.origin,'any')
  assert.equal(z.input.guard,undefined)
  assert.equal(z.input.outside,'hold')
  z.input.radius=49
  z.input.origin='fixed'
  z.input.slots[1].range.lo=36
  const copy=JSON.parse(JSON.stringify(z))
  M.setVectorBasis(copy,'delta')
  assert.equal(copy.input.outside,'continue')
  assert.equal(copy.input.span,'height')
  assert.equal(copy.input.guard,13)
  assert.equal(copy.input.slots[1].range.lo,36)
  const snapshot=M.snapshot(copy,M.ports(copy)[1])
  assert.equal(snapshot.op.radius,undefined)
  assert.equal(snapshot.op.id,original.slots[1].id)
  assert.equal(snapshot.area.alternateVector,undefined)
  M.setVectorBasis(copy,'stick')
  assert.deepEqual(copy.input,z.input)
  const unrelated=M.zone('按键'),prior=structuredClone(unrelated)
  M.setVectorBasis(unrelated,'delta')
  assert.deepEqual(unrelated,prior)
}
console.log('PASS: shared touch ranges, independent distance/speed settings and snapshots')

{
  const z={...area,input:M.splitInput(M.regionInput('stick'))}
  const o=z.input
  const tracks=new Map()
  const frame=(...points)=>M.continuousFrame(z,o,tracks,new Map(points),0,2)
  // Neither direct calls nor a stale admission gate can restrict floating mode.
  assert.equal(o.origin,'any')
  const initial=structuredClone(z)
  M.setLandingRange(z,true)
  M.setLandingShape(o,'region')
  M.restrictStart(o,true)
  assert.deepEqual(z,initial)
  M.setOrigin(z,'fixed')
  for(const strict of [true,false]){
    M.setLandingRange(z,true)
    assert.equal(M.restricted(o),false)
    M.setLandingShape(o,'region')
    o.zone=52
    assert.deepEqual(M.geometry(z,o,[64,44],2).origin,[64,44])
    assert.deepEqual(M.geometry(z,o,[94,49],2).origin,[50,50])
    // The original landing owns the centre, crossing the boundary does not rebase.
    assert.equal(frame([7,[65,50]]).value.travel,0)
    assert.ok(frame([7,[94,50]]).value.travel>0)
    assert.equal(frame([7,[65,50]]).value.travel,0)
    frame()
    assert.ok(frame([7,[94,50]]).value.travel>0)
    assert.equal(frame([7,[50,50]]).value.travel,0)
    assert.ok(frame([7,[65,50]]).value.travel>0)
    frame()
    M.restrictStart(o,true)
    assert.equal(o.startZone,'region')
    assert.ok(frame([7,[94,49]]).rejected)
    assert.ok(frame([7,[50,50]]).rejected)
    assert.equal(frame([7,[64,44]]).value,undefined)
    assert.equal(frame([7,[64,44]],[8,[65,50]]).current.id,8)
    assert.ok(frame([7,[60,50]]).rejected)
    frame()
    assert.equal(frame([7,[65,50]]).value.travel,0)
    assert.ok(frame([7,[96,50]]).value.travel>0)
    frame()
    M.restrictStart(o,false)
    assert.deepEqual([o.origin,o.startZone,o.zone],['region',undefined,52])
    assert.ok(frame([7,[94,50]]).value.travel>0)
    frame()
    M.restrictStart(o,strict)
    const center=structuredClone(o)
    M.setOrigin(z,'any')
    assert.equal(M.landingZone(o),false)
    assert.deepEqual([o.origin,o.startZone],['any',undefined])
    assert.equal(frame([7,[94,50]]).value.travel,0)
    assert.ok(frame([7,[50,50]]).value.travel>0)
    frame()
    assert.equal(frame([7,[18,50]]).value.travel,0)
    frame()
    const reopened=JSON.parse(JSON.stringify(z))
    M.setOrigin(reopened,'fixed')
    assert.deepEqual(reopened.input,center)
    M.setOrigin(z,'fixed')
    assert.deepEqual(o,center)
    M.setLandingRange(z,false)
    assert.deepEqual([o.origin,o.startZone,o.zone],['fixed',undefined,52])
    assert.deepEqual(M.geometry(z,o,[94,49],2).origin,[50,50])
    M.setOrigin(z,'any')
    M.setOrigin(z,'fixed')
    assert.equal(M.landingZone(o),false)
  }
  M.setLandingRange(z,true)
  assert.equal(o.origin,'region')
  M.restrictStart(o,true)
  M.setLandingShape(o,'circle')
  assert.deepEqual([o.origin,o.startZone],['circle','circle'])
  assert.ok(frame([7,[65,50]]).rejected,'circle respects physical aspect')
  frame()
  const part={...z,x:25,w:50}
  assert.equal(M.continuousFrame(part,o,tracks,new Map([[7,[20,50]]]),0,2).current,undefined)
  assert.ok(M.continuousFrame(part,o,tracks,new Map([[7,[50,50]]]),1,2).rejected)
  frame()
  o.outside='stop'
  const within=x=>M.continuousFrame(part,o,tracks,new Map([[7,[x,50]]]),2,2)
  assert.ok(within(50).current)
  assert.equal(within(80).current,undefined)
  assert.ok(within(50).rejected)
  frame()
  const legacy={...z,input:{...o,origin:'region'}}
  delete legacy.input.startZone
  assert.deepEqual(M.geometry(z,legacy.input,[94,49],2).origin,[50,50])
  assert.deepEqual(M.geometry(z,legacy.input,[64,44],2).origin,[64,44])
  M.restrictStart(legacy.input,true)
  assert.equal(legacy.input.origin,'region')
  assert.equal(legacy.input.startZone,'region')
  const floating={...o,origin:'any',startZone:'region'}
  assert.equal(M.restricted(floating),false)
  assert.equal(M.landingZone(floating),false)
  assert.deepEqual(M.geometry(z,floating,[95,50],2).origin,[95,50])
  assert.equal(M.sample(z,floating,{},[95,50],0,2).travel,0)
  const saved={...o,origin:'fixed',startZone:'region'}
  assert.equal(M.restricted(saved),true)
  assert.deepEqual(M.geometry(z,saved,[65,50],2).origin,[65,50])
  M.restrictStart(saved,false)
  assert.equal(M.restricted(saved),false)
  assert.deepEqual(M.geometry(z,saved,[95,50],2).origin,[50,50])
  assert.deepEqual(M.geometry(z,saved,[65,50],2).origin,[65,50])
  const whole=M.snapshot(z,M.ports(z)[0])
  z.input.slots=M.vectorPreset(z,'eight',()=>undefined).slots
  p.touchBoard={version:6,zones:[z],raw:false}
  p.bindings={}
  p.params[key(current)]={}
  assert.equal(M.prepare('in',pad),true)
  const mapped=structuredClone(p.params[key(current)])
  assert.deepEqual(mapped.touchInput,M.ports(z).map(o=>M.snapshot(z,o)))
  p.params[key(current)]={touchInput:[whole]}
  assert.equal(M.prepare('in',pad),false,'an old whole assignment cannot be appended to eight directions')
  assert.equal(z.input.slots.length,4)
  delete p.touchBoard
  p.params[key(current)]=mapped
  assert.ok(M.prepare('in',pad))
  assert.equal(M.vectorMode(p.touchBoard.zones[0].input),'eight')
  assert.deepEqual(p.params[key(current)],mapped)
}
console.log('PASS: independent stick origins, latched per-contact start zones and one binding for the whole eight-direction group')
