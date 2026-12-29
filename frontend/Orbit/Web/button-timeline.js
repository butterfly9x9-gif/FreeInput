// Only the selected gesture has an illustration. The list is the binding overview.
const sampleTap=90
function buttonChoices(names=rowNames){
  const paths=[
    'M7 1h2v7h3v2h-2v2H6v-2H4V8h3zM2 13h12v2H2z',
    'M7 1h2v2h2v2h2v2H9v5H7V7H3V5h2V3h2zM2 13h12v2H2z',
    'M5 1h6v2h2v2h2v6h-2v2h-2v2H5v-2H3v-2H1V5h2V3h2z M5 3v2H3v6h2v2h6v-2h2V5h-2V3z M7 4h2v4h2v2H7z',
    'M3 2h2v5h2v2H5v2H3V9H1V7h2zM11 2h2v5h2v2h-2v2h-2V9H9V7h2zM1 13h6v2H1zM9 13h6v2H9z',
    'M1 2h9v5h5v8H6v-5H1z M3 4v4h5V4z M8 10v3h5V9h-3v1z'
  ]
  return [0,3,2,4,1].map(k=>`<div class="keyLane" data-row="${k}">
    <button class="laneName">
      <b><svg viewBox="0 0 16 16" aria-hidden="true"><path fill="currentColor" fill-rule="evenodd" d="${paths[k]}"/></svg>${names[k]}</b><span></span>
    </button></div>`).join('')
}

function gestureMarkup(){
  const step=`<div class="exampleStep"><div class="capBed"><div class="sampleCap"></div></div><b></b></div>`
  return `<div class="keyExample">
    ${step}
    <div class="gestureLink">
      <button class="timeHandle" role="slider" title="左右拖动调整时间，按住 Shift 精调"></button>
      <div class="exampleArrow"><i></i></div><span class="meterLabel"></span>
    </div>
    ${step}
    <button class="choosePartner" aria-label="选择组合按键" hidden></button>
  </div>`
}

function buttonExample(panel,changeTime,saveField,choosePartner){
  const get=q=>panel.querySelector(q)
  const steps=[...panel.querySelectorAll('.exampleStep')]
  const caps=steps.map(s=>s.querySelector('.sampleCap'))
  const time=get('.timeHandle'),link=get('.gestureLink'),choose=get('.choosePartner')
  const bar=get('.exampleArrow i'),meter=get('.meterLabel')
  let drag,index,value,name,partner
  choose.onclick=choosePartner
  function configure(row,p,key,other){
    name=key
    partner=other
    const chord=row===4,timed=chord&&p.order!=='held'
    index=timingRows.indexOf(row)
    time.hidden=index<0||chord&&!timed
    choose.hidden=!chord
    link.classList.toggle('meter',row>=1)
    link.classList.toggle('simultaneous',chord&&!timed)
    if(!time.hidden){
      const [field,label,min,max]=keyTiming[index]
      value=p[field]
      time.setAttribute('aria-label',label)
      time.setAttribute('aria-valuemin',min)
      time.setAttribute('aria-valuemax',max)
      time.setAttribute('aria-valuenow',value)
      time.setAttribute('aria-valuetext',value+' 毫秒')
      time.textContent=(row===1?'持续 ':'')+value+' ms'+(row>=3?' 内':'')
    }
    steps[1].querySelector('.capBed').hidden=row===2
    const captions=[
      ['未按下',p.exclusive?'等待判定':'按下即触发'],
      ['按住','松开时触发'],
      ['按住不放','长按触发'],
      ['按下再松开','再按一次触发'],
      [p.order==='ordered'?'先按住':'按住',other?'同时激活触发':'选择控件']
    ][row]
    const symbols=[name,chord?other||'？':name]
    for(const [i,cap] of caps.entries()){
      const text=symbols[i]
      cap.textContent=text
      cap.title=text
      const units=[...text].reduce((n,c)=>n+(c.charCodeAt(0)>255?1:.62),0)
      cap.style.fontSize=Math.min(text.length<=2?34:text.length<=4?23:15,Math.max(12,Math.floor(82/units)))+'px'
      steps[i].querySelector('b').textContent=captions[i]
    }
  }
  function update({row,params:p,edges,members,results,now,running,hits,actions,primaryDown,partnerCount,lead}){
    const last=edges.at(-1),up=edges[0]?.[1]
    const duration=last?(last[1]??now)-last[0]:0
    const gap=up!=null?(edges[1]?.[0]??now)-up:0
    const hit=results[row].length>0
    const held=primaryDown
    const memberTime=[...members.values()].flat().map(([a])=>a)
    const partnerHeld=partnerCount>0
    // A step can sink only while that specific input is physically down.
    const first=held&&(row===1||row===2||row===4||row===3&&edges.length===1)
    const second=row===4?partnerHeld:held&&(row===0||row===3&&edges.length===2)
    caps[0].classList.toggle('pushed',first)
    caps[1].classList.toggle('pushed',second)
    const result=get('.keyReadout .keyResult')
    result.hidden=!hit
    let progress=0,label=''
    if(row===1){
      const start=results[1].at(-1)?.[0]
      const elapsed=start==null?0:Math.max(0,now-start)
      progress=elapsed/p.releaseMs
      label=start==null?'松开后计时':progress<1?'还剩 '+(p.releaseMs-elapsed)+' ms':'已结束'
      steps[1].querySelector('b').textContent=start==null?'松开时触发':progress<1?'持续触发中':'触发结束'
    }
    if(row===2){
      progress=duration/p.hold
      label=last?duration+' ms':'按住时长'
      steps[1].querySelector('b').textContent=!last?'长按触发':hit?'已达时长':held?'按住中':'未触发'
    }
    if(row===3){
      progress=gap/p.doubleMs
      label=edges.length===2?'间隔 '+gap+' ms':up==null?'松开后计时':gap>p.doubleMs?'已超时':'还剩 '+(p.doubleMs-gap)+' ms'
    }
    const count=p.any?1:Math.max(1,p.members.length)
    const ready=Number(held)+Math.min(count,partnerCount)
    const simultaneous=p.order==='held'
    // For unordered chords the partner may be down before the primary.
    const firstMember=p.order==='unordered'?Math.min(0,...memberTime):0
    const elapsed=last?(results[4][0]?.[0]??(last[1]??now))-firstMember:lead
    if(row===4){
      if(simultaneous){
        progress=ready/(1+count)
        label=partner?'已按下 '+ready+' / '+(1+count):'同时按住'
      }else{
        progress=elapsed/p.chordMs
        label=hit?'间隔 '+elapsed+' ms':elapsed>p.chordMs?'已超时':!last&&!lead?
          p.order==='ordered'?'主键先按':'不限顺序':'还剩 '+(p.chordMs-elapsed)+' ms'
      }
    }
    if(meter.textContent!==label)meter.textContent=label
    bar.style.width=Math.min(100,Math.max(0,progress*100))+'%'
    if(drag)return '向右拖动增加时间，向左拖动减少时间'
    if(!last){
      return [
        '按一下左侧的按键，看看会触发哪些行为。',
        '试着按住左侧按键，再松开。',
        '按住左侧按键试一试，松开后会显示实际时长。',
        '从第一次松开算起。试着在左侧连按两次。',
        !partner?'先选择组合成员。':p.order==='ordered'?'按住主键后按 Shift 模拟组合成员。':'用 Shift 模拟组合成员，与左侧按键一起按住。'
      ][row]
    }
    const measure=row===1&&hit?'持续 '+p.releaseMs+' ms':row===3&&edges.length>1?'间隔 '+gap+' ms':row===4&&!simultaneous&&memberTime.length?'间隔 '+elapsed+' ms':'按住 '+duration+' ms'
    if(hit){
      const success=rowNames[row]+'成功'
      return actions.length
        ? {text:measure+'　'+success+'　触发 ',actions}
        : measure+'　'+success+'　尚未绑定行为'
    }
    if(row===2&&duration<p.hold){
      const text=measure+'　还差 '+(p.hold-duration)+' ms'+(held?'':' 才能触发长按')
      return actions.length?{text:text+'　已触发 ',actions}:text
    }
    if(row===3){
      if(held&&edges.length===1)return '松开后再按一次'
      if(edges.length===1)return gap<=p.doubleMs?'在进度条走完前再按一次':'没有在 '+p.doubleMs+' ms 内再按，双击未触发'
    }
    if(row===4&&!partner)return '请选择组合成员'
    if(row===4&&p.order==='ordered'&&memberTime.some(t=>t<=0))return '请先按住主键，再按组合成员'
    if(row===4&&!simultaneous&&elapsed>p.chordMs)return '超过 '+p.chordMs+' ms，组合键未触发'
    if(row===4&&!memberTime.length)return held?'保持按住，再按 Shift 模拟组合键':'未同时按住组合键'
    if(row===1&&held)return '松开时触发'
    if(row===0&&hits.some(n=>n!==rowNames[1])){
      const text='普通按压已跳过　已触发 '
      return actions.length?{text,actions}:text+hits.filter(n=>n!==rowNames[1]).join('、')
    }
    return measure+(running?'　等待判定':'　未触发'+rowNames[row])
  }
  time.onpointerdown=e=>{
    if(e.button||!e.isPrimary||drag)return
    time.setPointerCapture(e.pointerId)
    drag={index,x:e.clientX,initial:value,rate:(e.shiftKey?1:5)*panel.offsetWidth/panel.getBoundingClientRect().width}
  }
  time.onpointermove=e=>{
    if(!drag||!time.hasPointerCapture(e.pointerId))return
    changeTime(drag.index,drag.initial+(e.clientX-drag.x)*drag.rate,false)
  }
  time.onpointerup=e=>{
    if(!drag||!time.hasPointerCapture(e.pointerId))return
    time.onpointermove(e)
    drag=null
    saveField(keyTiming[index][0])
    changeTime(index,value,false)
  }
  time.onlostpointercapture=()=>{
    if(!drag)return
    const {index,initial}=drag
    drag=null
    changeTime(index,initial,false)
  }
  time.onkeydown=e=>{
    const [,,min,max]=keyTiming[index]
    const step=e.shiftKey?1:10
    const next={ArrowLeft:value-step,ArrowDown:value-step,ArrowRight:value+step,ArrowUp:value+step,Home:min,End:max}[e.key]
    if(next==null)return
    e.preventDefault();e.stopPropagation()
    changeTime(index,next)
  }
  return {configure,update,get drag(){return drag},clear(){drag=null}}
}
