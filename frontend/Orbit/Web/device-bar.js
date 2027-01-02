const deviceBar=(()=>{
  const models=families.slice(2)
  const el=id=>document.getElementById(id)
  const lib=el('library'),settings=el('settings')
  // Original 36 x 22 sprites. Each row records the grip's outer and inner edges.
  // Draw at logical resolution so the two Switch silhouettes keep different colour mass.
  const tinyControllers=(()=>{
    const ink='#191820',cap='#fffdf7',cyan='#38cbea',red='#ff5855'
    const shapes=[
      [6,4,3,3,2,2,2,1,1,1,1,0,0,0,0,0,0,1,1,2,3,4],
      [6,4,3,2,2,1,1,1,1,0,0,0,0,0,0,0,0,0,1,2,3,4],
      [6,4,3,2,2,1,1,1,1,0,0,0,0,0,0,0,0,1,1,2,3,4],
      [6,5,4,3,3,2,2,2,1,1,1,1,0,0,0,0,0,0,1,1,2,3],
      [6,5,4,3,2,2,2,1,1,1,1,0,0,0,0,0,0,0,0,1,2,3]
    ]
    const inside=[
      [15,14,12,11,10,9,8,7],[14,13,12,11,10,9,8,7],[14,13,12,11,10,9,8,7],
      [14,11,10,9,9,8,8,7,6],[14,12,11,10,9,8,8,7,6]
    ]
    function draw(i){
      const xbox=i===0,sw=i===1||i===2,ds=i>2,edge=i===4
      const grid=Array.from({length:22},()=>Array(36).fill(''))
      function rect(x,y,w,h,color){
        for(let row=y;row<y+h;row++)grid[row].fill(color,x,x+w)
      }
      for(let y=0;y<22;y++){
        const a=shapes[i][y],b=inside[i][y-22+inside[i].length]??18
        const outside=y<=1?11:18
        for(let x=a;x<Math.min(b,outside);x++){
          for(const right of [false,true]){
            let fill=['#525665','#404456','#4e5364','#496cd5','#e5eaf8'][i]
            const accent=right?red:cyan
            if(xbox&&y>=13&&x>=b-4)fill='#97e253'
            if(sw&&i===1&&y>=9&&x<Math.min(y-6,9))fill=accent
            if(sw&&i===2){
              if(y<=3)fill='#e6e8ef'
              if(y>11)fill='#313344'
              if(y>=12&&(x<a+3||y>=19))fill=accent
            }
            if(i===3&&y>=18-Math.max(0,3-x))fill='#28479a'
            if(edge&&y>=8&&x>=Math.max(5,20-y))fill='#2b2d40'
            if(edge&&y>=16&&x<a+3)fill='#c1cde3'
            if(y<2)fill=cap
            grid[y][right?35-x:x]=fill
          }
        }
      }
      const hull=grid.map(line=>line.map(Boolean))
      grid.forEach((line,y)=>line.forEach((color,x)=>{
        if(color&&(!hull[y-1]?.[x]||!hull[y+1]?.[x]||!hull[y][x-1]||!hull[y][x+1]))grid[y][x]=ink
      }))
      // Silhouette bevels, coloured inner grip seams and socket plates.
      if(xbox){rect(16,3,4,1,'#97e253');rect(9,2,18,1,ink)}
      if(ds){
        rect(12,3,12,5,edge?'#477bff':ink)
        rect(13,3,10,4,cap)
        rect(15,8,6,3,edge?'#2b2d40':'#496cd5')
      }
      function disc(x,y,r,c){
        for(let j=-r;j<=r;j++)for(let k=-r;k<=r;k++)if(k*k+j*j<=r*r+r*.4)grid[y+j][x+k]=c
      }
      function stick(x,y,rim){
        disc(x,y,3,rim);disc(x,y,2,ink);rect(x-1,y-1,3,3,cap)
      }
      const dark=i===3?'#2e509f':ink
      if(i===3){disc(7,8,4,'#243e8a');disc(28,8,4,'#243e8a');disc(7,8,3,'#6389ee');disc(28,8,3,'#6389ee')}
      const dx=ds?7:12,dy=ds?8:11
      rect(dx-2,dy-1,5,3,dark);rect(dx-1,dy-2,3,5,dark)
      rect(dx,dy-2,1,5,cap);rect(dx-2,dy,5,1,cap)
      const fy=ds?8:7
      for(const [x,y] of [[28,fy-2],[26,fy],[30,fy],[28,fy+2]]){
        rect(x-1,y-1,2,2,edge?ink:cap)
      }
      stick(ds?13:7,ds?11:7,sw?cyan:ds?dark:'#363a4a')
      stick(ds?23:22,11,sw?red:ds?dark:'#363a4a')
      if(!ds){rect(15,6,2,1,cap);rect(19,6,2,1,cap)}
      const paths=new Map()
      grid.forEach((line,y)=>{
        for(let x=0;x<36;){
          const c=line[x];let end=x+1
          while(end<36&&line[end]===c)end++
          if(c)paths.set(c,(paths.get(c)||'')+'M'+x+' '+y+'h'+(end-x)+'v1H'+x+'Z')
          x=end
        }
      })
      return '<svg class="sprite" viewBox="0 0 36 22" shape-rendering="crispEdges" aria-hidden="true">'+
        [...paths].map(([c,p])=>'<path fill="'+c+'" d="'+p+'"/>').join('')+'</svg>'
    }
    return shapes.map((_,i)=>draw(i))
  })()
  const icons={
    pad:'M4 3h3v1h4V3h3v1h1v1h1v2h1v3h1v4h-1v1h-2v-1h-1v-1h-1v-1H5v1H4v1H3v1H1v-1H0v-4h1V7h1V5h1V4h1z M4 6v1H3v2h1v1h2V9h1V7H6V6z M12 6v2h2V6z M10 8v2h2V8z',
    mouse:'M7 1h4v1h2v2h1v2h1v7h-1v2h-2v1H6v-1H4v-2H3V6h1V4h1V2h2z M8 2v2H7v3H4v1h10V7h-3V4h-1V2z M8 5h2v2H8z',
    keyboard:'M1 4h16v1h1v9H0V5h1z M2 6v1h2V6z M5 6v1h2V6z M8 6v1h2V6z M11 6v1h2V6z M14 6v1h2V6z M2 8v1h2V8z M5 8v1h2V8z M8 8v1h2V8z M11 8v1h2V8z M14 8v1h2V8z M5 11v1h8v-1z',
    cart:'M2 1h12v2h2v14H2z M4 4v6h10V4z M5 13v3h1v-3z M8 13v3h1v-3z M11 13v3h1v-3z M6 6h6v2H6z',
    gear:'M7 1h4v2h2V2h2v1h1v2h-1v2h2v4h-2v2h1v2h-1v1h-2v-1h-2v2H7v-2H5v1H3v-1H2v-2h1v-2H1V7h2V5H2V3h1V2h2v1h2z M7 6v1H6v4h1v1h4v-1h1V7h-1V6z'
  }
  const icon=k=>'<svg class="pixel" viewBox="0 0 18 18" aria-hidden="true"><path fill-rule="evenodd" d="'+icons[k]+'"/></svg>'
  const caret='<i class="notch" aria-hidden="true"></i>'

  function paintProfile(){
    if(lib.querySelector('.profileName')?.textContent===layers.base().name)return
    lib.title=lib.ariaLabel='配置库 / '+layers.base().name
    lib.innerHTML=icon('cart')+'<span class="profileName">'+escapeText(layers.base().name)+'</span>'+caret
    settings.innerHTML=icon('gear')+'设置'
  }

  let devices=[],chosen='',tracked=''
  const modelName={DSE:'DualSense Edge',DualSense:'DualSense',DS4:'DUALSHOCK 4'}
  function readPads(){
    let pads=[]
    try{pads=Array.from(navigator.getGamepads?.()||[]).filter(p=>p?.connected)}catch{}
    const list=Array.from(nativePads.values(),({key,kind,product})=>({key,kind,product,name:modelName[kind]}))
    // A DualSense may also become visible through Gamepad after the first press.
    // Keep its native stream. Never combine reports from two different pads.
    const unmatched=list.slice()
    for(const p of pads){
      const id=p.id||'手柄'
      const product=Number.parseInt(id.match(/054c.*?(0df2|0ce6|05c4|09cc)(?![0-9a-f])/i)?.[1],16)||0
      const sony=sonyProducts.get(product)||(/DualSense Edge/i.test(id)?'DSE':/DualSense/i.test(id)?'DualSense':/DualShock 4/i.test(id)?'DS4':null)
      const match=unmatched.findIndex(d=>product?d.product===product:d.kind===sony)
      if(match!==-1){unmatched.splice(match,1);continue}
      const kind=sony||(p.mapping==='standard'?'Xbox':'通用 HID')
      list.push({key:'pad'+p.index,index:p.index,kind,product,name:modelName[kind]||id,
        buttons:p.buttons.length,axes:p.axes.length})
    }
    return list.map((d,i)=>({...d,name:d.name+(list.some(other=>other!==d&&other.name===d.name)?' #'+String(i+1).padStart(2,'0'):'')}))
  }
  function syncSources(list,live){
    devices=list.map((d,i)=>({...d,name:d.name+(list.filter(e=>e.name===d.name).length>1?' #'+(i+1):'')}))
    const match=devices.find(d=>d.key===live?.key)
    chooseInput(match?{...live,name:match.name}:null)
  }
  function chooseInput(next){
    const before=activeInput
    activeInput=next||null
    chosen=next?.key||''
    if(before?.key!==next?.key||before?.kind!==next?.kind||before?.signature!==next?.signature){
      deviceLibrary.attach(next)
      if(behaviorLink)window.chrome.webview.postMessage({type:'freeinput-diagnostics',
        input:!next?'none':next.driver||nativePads.has(next.key)?'native':'standard'})
      if(behaviorLink)mappingTrace.observe(null)
      if(mode!=='intro'&&!detail.open){
        clearBuild()
        if(mode==='in')equipment.dataset.type=''
        render()
      }
      if(overlay.open&&el('source'))paintSettings()
      if(overlay.open&&overlay.hasAttribute('data-diagnostic'))diagnosticPanel.refresh()
    }
    refreshInput()
  }
  function refreshPads(){
    if(window.orbitSources)return
    const list=readPads()
    const signature=JSON.stringify(list)
    if(tracked===signature)return
    tracked=signature
    devices=list
    chooseInput(list.find(a=>a.key===chosen)||list.find(a=>a.kind===activeInput?.kind)||list[0])
  }
  function refreshInput(){
    if(mode==='in')mount(equipment.querySelector('.devices'))
  }
  const compact=s=>{
    const match=s.match(/^(.*?)(\s+(?:(?:USB|Bluetooth|Wireless|无线接收器)\s+)?(?:#\d+|[0-9a-f]{4,}))$/i)
    return '<span class="identity">'+escapeText(match?match[1]:s)+'</span>'+(match?'<span class="suffix">'+escapeText(match[2])+'</span>':'')
  }
  const tab=(name,active,kind,attrs)=>'<button class="unit" '+attrs+' aria-pressed="'+active+'" title="'+escapeText(name)+'">'+icon(kind)+compact(name)+'</button>'
  function inputKeys(){
    if(!devices.length)return '<span class="idle">未连接手柄</span>'
    const single=devices.length===1&&!!chosen
    return devices.map(a=>tab(a.name,chosen===a.key,'pad','data-pad="'+a.key+'"'+(single?' disabled':''))).join('')
  }
  let recent
  const modelChoices=()=>models.map((k,i)=>'<button data-family="'+k+'" aria-pressed="'+(k===recent)+'" aria-label="'+k+(padDefaults.enabled(k)?' · 已开启整套映射':'')+'" data-defaults="'+padDefaults.enabled(k)+'">'+tinyControllers[i]+'<span>'+k+'</span></button>').join('')
  function outputKeys(){
    const virtual=models.includes(family)
    if(virtual)recent=family
    else if(!recent)recent=models.includes(db.lastViewedPad)?db.lastViewedPad:models[0]
    let keys=['鼠标','键盘'].map((k,i)=>tab(k,k===family,i?'keyboard':'mouse','data-family="'+k+'"')).join('')
    const attrs=virtual?'data-menu="model" aria-haspopup="true" aria-expanded="false"':'data-family="'+recent+'"'
    keys+='<div class="padChoice" data-active="'+virtual+'"><button class="deviceName" '+attrs+
      ' aria-label="'+(virtual?'选择虚拟手柄，当前 ':'返回虚拟手柄 ')+recent+'">'+tinyControllers[models.indexOf(recent)]+'<span>'+recent+'</span></button>'+
      '<button class="choosePad" data-menu="model" aria-label="展开虚拟手柄型号" aria-haspopup="true" aria-expanded="false">'+caret+'</button></div>'
    if(virtual)keys+=padDefaults.switchMarkup(family)
    return '<div class="units">'+keys+'</div>'
  }
  function mount(host){
    if(!host)return
    host.innerHTML=mode==='in'?'<div class="units">'+inputKeys()+'</div>':outputKeys()
    if(mode==='in'&&devices.length>1){
      const row=host.firstChild
      if(row.scrollWidth>740||row.offsetWidth>740){
        const more=document.createElement('button')
        more.className='morePads'
        more.setAttribute('aria-haspopup','true')
        more.setAttribute('aria-expanded','false')
        more.dataset.menu='pads'
        row.append(more)
        const removable=[...row.querySelectorAll('.unit[aria-pressed=false]')].reverse()
        let hidden=0
        do{
          removable.shift().remove()
          more.innerHTML='另 '+(++hidden)+' 台'+caret
        }while(removable.length&&row.scrollWidth>740)
      }
    }
  }
  function closeMenu(focus=false){
    const menu=el('deviceOptions')
    if(!menu)return
    for(const b of menu.closest('.devices').querySelectorAll('[data-menu]'))b.ariaExpanded=false
    if(focus)menu.trigger.focus({preventScroll:true})
    menu.remove()
  }
  function openMenu(trigger,keyboard){
    if(el('deviceOptions'))return closeMenu(true)
    const inputs=trigger.dataset.menu==='pads'
    const pop=document.createElement('div')
    pop.id='deviceOptions';pop.trigger=trigger;pop.role='group'
    pop.ariaLabel=inputs?'选择输入设备':'选择虚拟手柄型号'
    const row=trigger.closest('.devices')
    if(inputs){
      for(const a of devices){
        const button=document.createElement('button')
        button.title=button.textContent=a.name
        button.ariaPressed=a.key===chosen
        button.dataset.pad=a.key
        pop.append(button)
      }
    }else{
      pop.innerHTML=modelChoices()
      pop.className='picker'
    }
    for(const b of row.querySelectorAll('[data-menu]'))b.ariaExpanded=true
    row.append(pop)
    const anchor=inputs?trigger:trigger.closest('.padChoice')
    const box=anchor.getBoundingClientRect(),outer=row.getBoundingClientRect()
    const factor=outer.width/row.offsetWidth
    const left=inputs?(box.right-outer.left)/factor-pop.offsetWidth:((box.left+box.right)/2-outer.left)/factor-pop.offsetWidth/2
    pop.style.left=Math.max(0,Math.min(row.offsetWidth-pop.offsetWidth,left))+'px'
    if(keyboard)(pop.querySelector('[aria-pressed=true]')||pop.firstElementChild)?.focus({preventScroll:true})
  }
  equipment.addEventListener('click',e=>{
    const b=e.target.closest('.devices button')
    if(!b)return
    if(b.dataset.menu)return openMenu(b,e.detail===0)
    if(b.dataset.pad){
      closeMenu()
      if(window.orbitSources)sourceSession.request(b.dataset.pad)
      else chooseInput(devices.find(d=>d.key===b.dataset.pad))
    }
    if(b.closest('#deviceOptions'))closeMenu()
    // All data-family choices continue to the existing handler.
  })
  document.addEventListener('pointerdown',e=>{if(!e.target.closest('#deviceOptions,[data-menu]'))closeMenu()},true)
  document.addEventListener('focusin',e=>{if(!e.target.closest('#deviceOptions,[data-menu]'))closeMenu()})

  window.addEventListener('keydown',e=>{
    const menu=el('deviceOptions')
    if(!menu)return
    if(e.key==='Escape'){
      closeMenu(true);e.stopImmediatePropagation();return
    }
    if(e.target.closest('[data-menu]')&&e.key.startsWith('Arrow')){
      ;(menu.querySelector('[aria-pressed=true]')||menu.firstElementChild)?.focus();e.preventDefault();e.stopImmediatePropagation();return
    }
    if(e.target.closest('#deviceOptions')&&e.key.startsWith('Arrow')){
      const b=e.target
      const next=['ArrowLeft','ArrowUp'].includes(e.key)?b.previousElementSibling||menu.lastChild:b.nextElementSibling||menu.firstChild
      next.focus();e.preventDefault();e.stopImmediatePropagation();return
    }
  },true)
  window.addEventListener('gamepadconnected',refreshPads)
  window.addEventListener('gamepaddisconnected',refreshPads)
  return {mount,paintProfile,refreshPads,refreshInput,closeMenu,syncSources}
})()
