// Preserve the physical report next to the signal being previewed. Synthetic
// controls (a dragged stick or a gate key) must not replace the real LS / RS.
function scriptControls(sample,device){
  const keys=sample?.keys||{},axes=sample?.axes||[],travel=sample?.travel||{}
  const kind=device?.kind||'DSE'
  const hat=['↑','→','↓','←']
  const names=(device?.order||sonyButtons[kind]||Object.keys(keys)).filter(k=>!hat.includes(k)&&(!triggerIds.includes(k)||kind.startsWith('Switch')))
  const signed=v=>Math.round(clampUnit(v||0)*(v<0?32768:32767))
  return {kind,names,keys:names.map(k=>+!!keys[k]),touch:sample?.touch||[],
    hats:[hat.reduce((m,k,i)=>keys[k]?m|1<<i:m,0)],
    axes:[0,1,2,3].map(i=>signed(axes[i])).concat(triggerIds.map(k=>Math.round((travel[k]||0)*65535)-32768))}
}

// Use the SDK's output-free observer, with an extra pair of axes for calibrated
// displacement. Each distinct preview stream has its own clock and Lua state.
function stickScriptPreview(){
  const bridge=window.freeInputMapping&&window.chrome?.webview
  const type='freeinput-instrument',streams=new Map()
  function receive({data}){
    if(data?.type!==type)return
    for(const s of streams.values())if(data.session===s.session){
      const node=Object.values(data.result?.processors||{})[0]
      if(node?.position&&node.level){
        const [x,y]=node.position,[u,v]=node.level
        s.point={monitors:node.monitors,r:Math.hypot(x,y)*100,a:stickTurn(Math.atan2(x,-y)*180/Math.PI),
          value:Math.hypot(u,v),outputAngle:stickTurn(Math.atan2(u,-v)*180/Math.PI)}
      }
      else if(!s.failed){s.failed=true;layoutNotice('无法预览整形脚本 · '+(data.error||'无有效信号'))}
    }
  }
  bridge?.addEventListener('message',receive)
  function reset(){
    for(const {session} of streams.values())bridge.postMessage({type,session,close:true})
    streams.clear()
  }
  function read(shape,x,y,bounds){
    if(!bridge||!shape.on||!shape.customFilters?.some(v=>v.enabled))return null
    const sample=activeInput&&nativePads.get(activeInput.key)
    const live=sample&&sample.at!==-Infinity&&(sample.driver||performance.now()-sample.at<250)
    const c=scriptControls(live?sample.sample:null,live?sample:null)
    const {form,dead,end,customFilters}=shape
    const stickShape={on:true,form,dead,end,customFilters}
    const key=JSON.stringify([stickShape,bounds,c.kind,c.names])
    const [left,right,up,down]=bounds
    let s=streams.get(key),observe
    if(!s){
      s={session:crypto.randomUUID(),seq:0};streams.set(key,s)
      // Mirror available seats, including half and quarter sticks. The SDK
      // applies the shape and bounds, and reports both position and strength.
      const a='HidAxis7',b='HidAxis8',port='preview-pair'
      const members=[up?b:null,left?a:null,right?a:null,down?b:null]
      observe={port,settings:{stickShape},
        profile:{controller:{kind:c.kind,ports:[...c.names,a,b]},
          layout:{boards:{[c.kind]:{bundles:[{id:port,shape:'stick',members}]}}}}}
    }
    const raw=v=>Math.round(clampUnit(v)*(v<0?32768:32767))
    const atNs=Math.round(performance.now()*1e6)
    if(!s.failed&&(!s.time||atNs-s.time>1000000)){
      s.time=atNs
      const frame={atNs,preview:true,keys:c.keys,hats:c.hats,touch:c.touch,axes:[...c.axes,raw(right?x:-x),raw(down?y:-y)]}
      bridge.postMessage({type,session:s.session,seq:++s.seq,observe,frame})
    }
    return s.point
  }
  return {read,reset,close(){reset();bridge?.removeEventListener('message',receive)}}
}
