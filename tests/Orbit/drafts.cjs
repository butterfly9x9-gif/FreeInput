'use strict'
const assert=require('node:assert/strict')
const fs=require('node:fs')
const path=require('node:path')
const crypto=require('node:crypto').webcrypto
const editor=(file,name)=>Function('crypto',fs.readFileSync(
  path.join(__dirname,'../../frontend/Orbit/Web',file),'utf8')+'\nreturn '+name)(crypto)
const draft=editor('workspace-draft.js','workspaceDraft')
const parameters=editor('gyro/parameter-editor.js','rigParameterEditor')

const seed={document:{actionIds:['a','b'],profiles:[{profileId:'game',params:{gain:1},name:'first'}]}}
const client=draft(seed)
const local=client.open(), p=local.profiles[0]
assert.throws(()=>{seed.document.profiles[0].params.gain=42},TypeError)
p.params.gain=3
const {command,submitted}=client.prepare(local,1)
assert.deepEqual(command.edits,[{path:['profiles','0','params','gain'],value:3}])
p.params.gain=4
const reply=structuredClone(submitted)
reply.profiles[0].params.gain=2
reply.profiles[0].name='renamed'
assert.equal(client.accept(local,submitted,reply),true)
assert.equal(local.profiles[0],p)
assert.equal(p.name,'renamed')
assert.equal(p.params.gain,4)
const next=client.prepare(local,2)
assert.deepEqual(next.command.edits,[{path:['profiles','0','params','gain'],value:4}])
local.actionIds.reverse()
assert.equal(client.accept(local,next.submitted,reply),false)
assert.equal(p.params.gain,4)
assert.deepEqual(client.pending(local,[{action:'a',rivals:['b'],options:[{port:'X'}]}])[0].index,1)

const m={shape:'球形',dead:6,end:10,y:2,z:3,endY:0,endZ:0,axis21_dead:1,axis21_end:0}
const state={stages:{space:m}}
let saves=0
const put=parameters(()=>state,v=>v.shape==='球形',2000,
  {peak:[{correction_limit:3},{correction_limit:8}]},()=>saves++)
put('stages.space.shape','椭球')
assert.deepEqual([m.dead,m.end],[1,0])
put('stages.space.endY',7)
assert.deepEqual([m.end,m.endY,m.endZ],[1.01,7,3.01])
put('stages.space.y',8)
assert.deepEqual([m.end,m.endY,m.endZ],[0,0,0])
put('stages.space.shape','球形')
assert.deepEqual([m.dead,m.end],[6,10])
put('stages.space.gain',19)
put('stages.space.startGain22',18)
assert.equal(m.gain,16)
assert.equal(m.startGain22,16)
put('stages.space.peakLevel',0.5)
assert.equal(m.correction,5.5)
assert.equal(saves,7)

// Layer rows keep stable identities and own both ends, parameters and drafts.
{
  const layerModel=editor('layer-model.js','layerModel')
  const base={profileId:'first',params:{'0|in|A':{hold:400}},stickDrafts:{LS:[1]},touchBoard:{zones:[1]},
    bindings:{0:{in:['A'],out:['键盘 / Q']},1:{in:['B'],out:[]}},
    behaviorLayers:[{id:'aim',rows:{a:{in:['A']}}},{id:'drive',rows:{}}]}
  const db={profile:0,profiles:[base,{profileId:'second',bindings:{},params:{}}],actionIds:['a','b']}
  const layers=layerModel(db)
  layers.select('aim')
  assert.deepEqual(layers.effective().bindings[0].out,[])
  assert.deepEqual(layers.effective().params,{})
  assert.equal(layers.effective().touchBoard,undefined)
  assert.equal(layers.effective().stickDrafts,undefined)
  layers.effective().params['0|in|A']={hold:200}
  layers.effective().stickDrafts={LS:[1]}
  layers.include('b')
  layers.collect()
  layers.select('drive')
  assert.deepEqual(layers.effective().bindings,{})
  assert.deepEqual(layers.effective().params,{})
  layers.select(null)
  base.bindings[0].out=['键盘 / E']
  base.bindings[1].out=['键盘 / W']
  base.stickDrafts.LS=[2]
  const replay=layerModel(JSON.parse(JSON.stringify(db)))
  replay.select('aim')
  assert.deepEqual(replay.effective().bindings[0].out,[])
  assert.deepEqual(replay.effective().bindings[1],{in:[],out:[]})
  assert.equal(replay.effective().params['0|in|A'].hold,200)
  assert.deepEqual(replay.effective().stickDrafts.LS,[1])
  layers.select('aim')
  db.profile=1
  assert.equal(layers.effective(),db.profiles[1])
  assert.equal(layers.current(),null)
}

// A recorded action from a previous shop is not already bound in this shop.
// Merely looking does not persist a row. Editing cannot import the base output.
{
  const model=editor('layer-model.js','layerModel')
  const shop={id:'shop',name:'商店',rows:{}}
  const base={bindings:{0:{in:['A'],out:['Q']}},params:{'0|in|A':{hold:540},'0|out|Q':{hz:12}},behaviorLayers:[shop]}
  const db={profile:0,profiles:[base],actionIds:['use'],history:{0:{in:['A'],out:[],layerSources:{'in|A':[['商店']]}}}}
  const layers=model(db)
  layers.select('shop')
  assert.deepEqual(layers.effective().params,{})
  assert.equal(layers.effective().bindings[0],undefined)
  layers.collect()
  assert.deepEqual(shop.rows,{})
  layers.effective().bindings[0]={in:['A'],out:[]}
  layers.effective().params['0|in|A']={hold:220}
  layers.collect()
  layers.refresh()
  assert.deepEqual(shop.rows.use,{member:true,in:['A'],out:[],params:{'in|A':{hold:220}}})
  assert.equal(layers.effective().params['0|out|Q'],undefined)
  assert.equal(base.params['0|in|A'].hold,540)
}
