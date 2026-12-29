// ANSI TKL. Coordinates are in standard key units. Existing IDs name the left modifiers.
const keyLayout=[]
function keyRow(x,y,keys){
  for(const entry of keys.split(' ')){
    const [name,units='1']=entry.split(':')
    if(name)keyLayout.push({name,x,y,w:Number(units)})
    x+=Number(units)
  }
}
keyRow(0,0,'Esc :1 F1 F2 F3 F4 :.5 F5 F6 F7 F8 :.5 F9 F10 F11 F12 :.5 PrtSc ScrLk Pause')
keyRow(0,1.5,'` 1 2 3 4 5 6 7 8 9 0 - = Back:2 :.5 Ins Home PgUp')
keyRow(0,2.5,'Tab:1.5 Q W E R T Y U I O P [ ] \\:1.5 :.5 Del End PgDn')
keyRow(0,3.5,"Caps:1.75 A S D F G H J K L ; ' Enter:2.25")
keyRow(0,4.5,'Shift:2.25 Z X C V B N M , . / RShift:2.75 :1.5 ↑')
keyRow(0,5.5,'Ctrl:1.25 Win:1.25 Alt:1.25 Space:6.25 RAlt:1.25 RWin:1.25 Menu:1.25 RCtrl:1.25 :.5 ← ↓ →')
function tkl(key){
  const labels={Back:'Backspace',Shift:'L Shift',RShift:'R Shift',Ctrl:'L Ctrl',RCtrl:'R Ctrl',Win:'L Win',RWin:'R Win',Alt:'L Alt',RAlt:'R Alt'}
  const aliases=layout().outputLabels
  // The switch plate sits under the translucent inactive caps, never under the gaps.
  let plate=''
  const caps=keyLayout.map(({name,x,y,w})=>{
    const left=14+42*x,top=14+42*y,width=42*w-4
    const arrow=y>=4.5&&x>=15
    const label=aliases?.['键盘 / '+name]||labels[name]||name
    const narrow=label.length*8+9>width
    const kind='cap'+(arrow&&label===name?' arrow':'')+(name==='F'||name==='J'?' home-key':'')+(narrow?' narrow':'')+(w>=1.5?' wide':'')
    plate+='M'+(left+3)+' '+(top+3)+'h'+(width-6)+'v30h-'+(width-6)+'Z'
    return key(name,kind,[left,top]).replace('style="','style="width:'+width+'px;')
      .replace('>'+name+'</button>','>'+escapeText(label)+'</button>')
  }).join('')
  // Recesses share the cap grid. Leave the half-unit gaps at case height.
  const wells='M11 11H55V56H11ZM95 11H265V56H95ZM284 11H454V56H284ZM473 11H643V56H473ZM662 11H790V56H662ZM11 74H643V284H11ZM662 74H790V159H662ZM704 200H748V242H790V284H662V242H704Z'
  const deck=`<svg class="casing" aria-hidden="true" viewBox="0 0 801 304">
    <path d="${chassis.keyboard}" fill="var(--housing)"/>
    <path d="M-6 288V14H0V5H8V-2H24V-6H777V-2H793V5H801V14H807V288H800V18H795V10H787V5H771V1H30V5H14V10H6V18H1V288Z" fill="var(--rim-light)"/>
    <path d="M-6 281H2V289H799V281H807V288H801V299H791V306H10V299H0V288H-6Z" fill="var(--lip)"/>
    <path d="M0 292H12V297H789V292H801V299H791V306H777V310H24V306H10V299H0Z" fill="var(--edge)"/>
    <path d="M10 298H791" stroke="currentColor" stroke-width="3"/>
    <path d="${chassis.keyboard}" fill="none" stroke="currentColor" stroke-width="4"/>
    <path d="${wells}" transform="translate(0 2)" fill="var(--rim-light)"/>
    <path d="${wells}" fill="var(--well)"/>
    <path d="${plate}" fill="var(--lip)"/>
    <g transform="translate(669 169) scale(.5)">
      <use href="#freeinput-mark" fill="currentColor"/>
      <image href="freeinput-wordmark.svg" x="64" y="11" width="165" height="20"/>
    </g>
  </svg>`
  return '<div class="keyboard tkl">'+deck+caps+'</div>'
}
// The same stepped outline clips the click target, cap and inset bevels.
// Local coordinates keep the artwork attached to the button during focus.
function outputMouse(key){
  // One primary button, mirrored around the scroll channel.
  const primary=[[32,0],[90,0],[90,15],[80,15],[80,21],[75,21],[75,118],[80,118],[80,124],[90,124],[90,146],[65,146],[65,142],[34,142],[34,138],[3,138],[3,122],[0,122],[0,38],[4,38],[4,23],[10,23],[10,13],[20,13],[20,6],[32,6]]
  const left='M'+primary.join('L')+'Z'
  const right='M'+primary.map(([x,y])=>[91-x,y]).join('L')+'Z'
  const palm=silhouette(190,[[95,10],[67,10],[67,6],[36,6],[36,2],[6,2],[6,66],[3,66],[3,93],[0,93],[0,144],[4,144],[4,160],[10,160],[10,172],[18,172],[18,182],[29,182],[29,190],[42,190],[42,196],[59,196],[59,200],[95,200]])
  // Back the three broad panels with an even tone when inactive caps dim.
  const deck=`<svg class="casing" aria-hidden="true" viewBox="0 0 258 387">
    <path d="${chassis.mouse}" fill="var(--ink)" stroke="var(--ink)" stroke-width="4"/>
    <path d="${palm}" transform="translate(34 165)" fill="#455d6b"/>
    <path d="M16 161H40V246H16ZM12 195H40V214H12Z" fill="var(--ink)"/>
    <g fill="#807d78" stroke="var(--ink)" stroke-width="4">
      <path d="${left}" transform="translate(37 17)"/>
      <path d="${right}" transform="translate(130 17)"/>
      <path d="${palm}" transform="translate(34 157)" stroke="none"/>
    </g>
  </svg>`
  const ribs=Array.from({length:6},(_,i)=>`M9 ${8+i*7}h12v3H9Z`).join('')
  const arrow='M7 12H10V9H13V6H17V9H20V12H23V16H18V13H12V16H7Z'
  const move='M18 0H22V3H25V6H28V10H24V7H22V23H18V7H16V10H12V6H15V3H18Z'
  function cap(i,x,y,w,h,shape,relief,mark=''){
    const name=mouse[i],custom=layout().outputLabels?.['鼠标 / '+name]
    const label=escapeText(custom||name)
    const svg=`<svg viewBox="0 0 ${w} ${h}" aria-hidden="true">
      <path d="${shape}" fill="var(--key-face,var(--plastic))"/>
      ${relief}
      <path d="${shape}" stroke="var(--rim,var(--ink))" stroke-width="4" fill="none"/>
      ${custom&&i!==3&&i!==4?'':mark}
    </svg>`
    return key(name,'mouse'+i,[x,y]).replace(' title="'+name+'"','')
      .replace('style="',()=>`aria-label="${label}" title="${custom?label+' / ':''}${name}" style="width:${w}px;height:${h}px;--cap-height:${h}px;--cap-path:path('${shape}');clip-path:var(--cap-path);`)
      .replace(/>([^<>]*)<\/button>$/,(_,text)=>'>'+svg+(custom?'<span>'+text+'</span>':'')+'</button>')
  }
  const slope=`<path d="M0 0H23V19H17V28H12V42H8V116H11V131H39V135H70V139H91V146H0Z" fill="var(--shade)"/>
    <path d="M0 0H91V6H34V12H23V18H0Z" fill="white" opacity=".55"/>`
  const heel=`<path d="M0 0H16V66H13V93H10V140H15V155H22V166H32V175H44V181H61V185H129V181H146V175H158V166H168V155H175V140H180V93H177V66H174V0H190V200H0Z" fill="var(--shade)"/>
    <path d="M16 0H174V8H149V12H118V16H72V12H41V8H16Z" fill="white"/>
    <path d="M23 28H30V69H27V96H24V133H17V94H20V67H23Z" fill="white" opacity=".8"/>`
  const wheel=`<path d="M5 4H25V49H5Z" fill="#fff" opacity=".12"/>
    <path d="${ribs}" fill="currentColor" opacity=".52"/>
    <path d="M4 4H8V49H4Z" fill="#9acfe0" opacity=".52"/>
    <path d="M22 4H26V49H22Z" fill="#9acfe0" opacity=".52"/>`
  const side='<path d="M0 33H25V39H0Z" fill="var(--shade)"/>'
  const letter=(x,y,text)=>`<text x="${x}" y="${y}" text-anchor="middle" fill="currentColor">${text}</text>`
  const cross=[0,90,180,270].map(a=>`<path transform="translate(75 91) rotate(${a} 20 21)" d="${move}" fill="currentColor"/>`).join('')
  return '<div class="mouse optical">'+deck+
    cap(0,37,17,91,146,left,slope,letter(36,78,'L'))+
    cap(1,130,17,91,146,right,'<g transform="translate(91 0) scale(-1 1)">'+slope+'</g>',letter(55,78,'R'))+
    cap(2,114,62,30,54,'M4 0H26V3H30V51H26V54H4V51H0V3H4Z',wheel)+
    cap(3,114,37,30,24,'M6 0H24V4H30V24H0V4H6Z','',`<path class="wheelArrow" d="${arrow}" fill="currentColor"/>`)+
    cap(4,114,117,30,24,'M0 0H30V20H24V24H6V20H0Z','',`<path class="wheelArrow" d="${arrow}" transform="translate(0 24) scale(1 -1)" fill="currentColor"/>`)+
    cap(5,12,163,25,39,'M5 0H25V39H0V5H5Z',side,letter(13,23,'1'))+
    cap(6,12,205,25,39,'M0 0H25V39H4V34H0Z',side,letter(13,23,'2'))+
    cap(7,34,157,190,200,palm,heel,cross)+'</div>'
}
const deviceGlyphs={
  Share:'M10 2V6M3 5L6 8M17 5L14 8M4 10H16V17H4Z',
  Options:'M3 5H17M3 10H17M3 15H17',
  '△':'M10 2.5L18.5 17.5H1.5Z',
  '□':'M3 3H17V17H3Z',
  '○':'M18 10A8 8 0 1 1 2 10A8 8 0 1 1 18 10',
  '×':'M3 3L17 17M17 3L3 17',
  '主页':'M2 10L10 3L18 10M5 8V17H15V8',
  '截图':'M2 2H18V18H2ZM14 10A4 4 0 1 1 6 10A4 4 0 1 1 14 10',
  '分享':'M3 11V17H17V11M10 13V3M5 8L10 3L15 8',
  '静音':'M7 9V6A3 3 0 0 1 12 4M4 9A6 6 0 0 0 16 9M10 15V18M7 18H13M2 17L18 2',
  View:'M6 7H17V16H6ZM3 12V4H14',
  Menu:'M3 5H17M3 10H17M3 15H17'
}

function padSymbol(name){
  return '<svg class="symbol" viewBox="0 0 20 20" stroke="currentColor" stroke-width="2" fill="none"><path d="'+deviceGlyphs[name]+'"/></svg>'
}
// Rotate only the cap and mark. The wall projects down for every direction.
function directionLayers(angle){
  const cap='M-8 -14H8L12 -10V7L3 15H-3L-12 7V-10Z'
  const face=(part,fill)=>`<path class="${part}" transform="rotate(${angle})" d="${cap}" fill="${fill}"/>`
  return `<g class="rocker-foot">${face('foot','currentColor')}</g>
    <g class="rocker-wall">${face('wall','var(--key-wall)')}</g>
    <g class="direction-top">
      ${face('top','var(--hover-fill,var(--key-face,var(--face)))')}
      <path transform="rotate(${angle})" d="M0 -5L6 3H-6Z" fill="currentColor" stroke="none"/>
    </g>`
}
function directionCap(angle,grouped=false){
  return `<svg class="compass-key" ${grouped?'data-base="dpad"':''} viewBox="-13 -13 26 26" aria-hidden="true" stroke="currentColor" stroke-width="2">${directionLayers(angle)}</svg>`
}

function gamepad(type,key){
  const edge=type==='DSE',sony=edge||type==='DS4',xbox=type==='Xbox'
  const isSwitch=type.startsWith('Switch')
  const kinds=[0,1,2,3].map(i=>shoulderRole(i,isSwitch)+(isSwitch&&i<2?' binary':''))
  kinds.push('stick','stick',...Array(4).fill('direction'),...Array(4).fill('face'))
  const model=type.replace(' ','')
  // Model-specific mounting points, shared button geometry.
  const [left,top,face,fy]={
    DSE:[150,122,450,122],
    DS4:[148,119,452,119],
    Xbox:[236,190,429,132]
  }[model]||[228,189,434,144]
  const stickX=edge?226:236
  const stickY=edge?180:158
  const positions=[...shoulderSlots(model),
    sony?[stickX,stickY]:xbox?[171,132]:[156,144],
    sony?[600-stickX,stickY]:xbox?[366,187]:[362,190],
    ...clusterOffsets('dpad').map(([x,y])=>[left+x,top+y]),
    ...clusterOffsets('face').map(([x,y])=>[face+x,fy+y])]
  if(sony){
    const row=edge?83:77
    const menuX=edge?206:215
    positions.push([menuX,row],[600-menuX,row],[300,77],
      [edge?282:300,edge?183:171],[300,edge?144:132])
    if(edge)positions.push([34,222],[566,222],[318,183],[235,244],[365,244])
  }
  else if(xbox)positions.push([264,114],[336,114],[300,70],[300,145])
  else positions.push([238,99],[362,99],[254,131],[346,131],[300,184],[300,131],[34,217],[566,217])
  const wells=stickBase('LS',...positions[4])+stickBase('RS',...positions[5])
  const extras=sony?['small','small','touch','aux','gyro','paddle','paddle','aux','fn-key','fn-key']:xbox?['small','small','aux','aux']:['small','small','aux','aux','gyro','aux','paddle','paddle']
  const names=ports(type)
  const leaders=extras.slice(0,names.length-kinds.length).flatMap((role,i)=>role==='paddle'?[positions[kinds.length+i]]:[])
    .map(([x,y])=>paddleLink(x,y,y,x>300)).join('')
  const decks=model==='DS4'?ds4ButtonDeck(left,top)+ds4ButtonDeck(face,fy):''
  const decor=decks+wells+(sony?'':clusterPlate('dpad',left,top,model))+clusterPlate('face',face,fy,model)
  return `<div class="pad editable replica ${model}">`+padCasing(model,decor,leaders)+
    names.map((name,i)=>{
      const kind=kinds[i]??extras[i-kinds.length]
      const unit=kind==='direction'?'dpad':kind==='face'?'face':name
      let html=key(name,kind+' slot'+i,positions[i]).replace('<button ',`<button data-unit="${unit}" aria-label="${name}" `)
      if(kind==='stick'){
        const press=key(stickSwitch[name],'stickPress',positions[i])
        return html+press.replace('<button ',`<button data-unit="${unit}" `)
      }
      if(kind==='direction'){
        const angle=[0,-90,90,180][i-6]
        html=html.replace('style="',`data-place="${i-6}" style="--arrow:${angle}deg;`)
        if(sony)return html.replace(/>[^<>]*<\/button>$/, '>'+directionCap(angle,true)+'</button>')
      }
      if(kind==='touch')html=touchControl(html,touchSurfaces[type])
      const icon=deviceGlyphs[name]&&!layout().outputLabels?.[type+' / '+name]
      const art=icon?padSymbol(name):kind==='gyro'?gyroArt:kind==='touch'?touchArt:null
      return html.replace(/>([^<>]*)<\/button>$/,(_,label)=>'>'+(art||'<span>'+label+'</span>')+'</button>')
    }).join('')+'</div>'
}
function device(type,key){
  if(type==='键盘')return tkl(key)
  if(type==='鼠标')return outputMouse(key)
  return gamepad(type,key)
}
