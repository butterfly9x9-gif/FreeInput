const $ = selector => document.querySelector(selector)
const families = ['鼠标','键盘','Xbox','Switch 1','Switch 2','DS4','DSE']
const buttons = ['LT','RT','LB','RB','LS','RS','↑','←','→','↓','Y','X','B','A','View','Menu']
const mouse = ['左键','右键','中键','滚轮上','滚轮下','侧键1','侧键2','移动']
// Share the grip outline between the opening animation and the interactive pad.
function silhouette(width,half){
  const mirror=half.slice().reverse().map(([x,y])=>[width-x,y])
  return 'M'+half.concat(mirror).map(pt=>pt.join(' ')).join('L')+'Z'
}
// Shared across input, output and the behaviour preview.
// Half outlines are drawn from the top centre to the lower bridge.
// Mirror the same path for the right half to keep the stepped edges aligned.
const contours={
  input:'M300 62H212V54H124V62H112V78H102V98H94V124H86V152H78V188H70V224H64V288H70V304H82V316H96V320H114V314H126V304H136V292H146V280H156V270H170V262H190V256H300',
  Xbox:'M300 35H158V47H146V58H136V71H126V87H118V107H110V129H102V151H94V175H86V199H78V231H70V302H76V317H84V327H92V334H130V326H140V317H149V308H157V299H165V290H173V281H181V272H189V263H197V254H206V245H300',
  Switch1:'M300 60H220V56H132V62H122V72H112V88H104V110H96V136H88V164H82V194H76V232H70V288H76V306H86V318H98V324H120V318H132V308H140V292H148V276H156V260H166V250H180V244H300',
  Switch2:'M300 54H138V60H124V68H112V82H104V102H96V128H88V162H80V204H72V280H78V298H88V310H100V318H120V312H132V302H142V286H150V270H160V258H172V250H188V244H300',
  DS4:'M300 43H215V37H134V45H122V53H112V63H104V79H96V111H88V159H80V195H72V235H65V280H73V296H83V306H95V314H119V306H131V298H141V288H151V272H159V250H167V226H175V206H183V196H202V204H248V196H280V188H300',
  DSE:'M300 41H130V49H118V59H108V75H100V99H92V131H84V171H76V209H68V277H76V301H84V317H94V327H126V319H136V303H144V279H152V255H160V239H170V229H192V237H202V247H212V254H258V247H268V237H278V227H300'
}
// Only the return edge (grip tips to bridge) has a lower sidewall.
function padPath(model,depth=0){
  const path=contours[model]
  const vertices=[]
  let x=300,y=0
  for(const [,axis,value] of path.matchAll(/([HV ])(\d+)/g)){
    if(axis==='H')x=+value
    else y=+value
    vertices.push([x,y])
  }
  if(depth){
    const outside=Math.min(...vertices.map(([x])=>x))
    const tip=vertices.findIndex(([x])=>x===outside)
    for(let i=tip+1;i<vertices.length;i++)vertices[i][1]+=depth
  }
  return silhouette(600,vertices)
}
// Mirror the mount centres. Sony shoulders sit directly below the trigger base.
function shoulderSlots(model='input'){
  const [x,triggerY,shoulderY]={
    input:[164,37,73],Switch1:[168,39,75],Switch2:[168,37,73],
    DS4:[173,14,46],DSE:[172,18,50],Xbox:[196,18,54]
  }[model]
  return [[x,triggerY],[600-x,triggerY],[x,shoulderY],[600-x,shoulderY]]
}
// Seat the stacked keys against the stepped shell, including during key travel.
function shoulderMounts(model){
  if(!['DS4','DSE'].includes(model))return ''
  return shoulderSlots(model).slice(0,2).map(([x,y])=>
    `<rect x="${x-35}" y="${y+16}" width="70" height="10" fill="var(--edge)" stroke="currentColor" stroke-width="2"/>`).join('')
}
function shoulderRole(index,digital=false){
  if(index>=2)return 'shoulder'
  return digital?'shoulder digital':'shoulder travel'
}
function paddleLink(x,y,anchorY,right,halfWidth=21){
  const joint=right?506:94
  const end=x+Math.sign(joint-x)*Math.min(halfWidth,Math.abs(joint-x))
  return `<g class="paddle-link"><path d="M${end} ${y}H${joint}V${anchorY}" fill="none" stroke="currentColor" stroke-width="2"/>
    <circle cx="${joint}" cy="${anchorY}" r="3" fill="currentColor"/></g>`
}
const chassis={
  pad:padPath('input'),
  mouse:silhouette(258,[[129,15],[67,15],[67,20],[54,20],[54,27],[44,27],[44,37],[38,37],[38,52],[34,52],[34,141],[37,141],[37,220],[34,220],[34,250],[31,250],[31,312],[35,312],[35,328],[41,328],[41,340],[49,340],[49,350],[60,350],[60,358],[73,358],[73,364],[90,364],[90,368],[129,368]]),
  keyboard:silhouette(801,[[400.5,-6],[24,-6],[24,-2],[8,-2],[8,5],[0,5],[0,14],[-6,14],[-6,288],[0,288],[0,299],[10,299],[10,306],[24,306],[24,310],[400.5,310]])
}
let shellNumber=0
function padInlays(model){
  const pair=(d,fill,other=fill)=>'<path d="'+d+'" fill="'+fill+'"/><path transform="translate(600 0) scale(-1 1)" d="'+d+'" fill="'+other+'"/>'
  const left='var(--left)',right='var(--right)'
  const grips='M42 134H76V148H86V162H96V176H106V190H116V204H126V218H140V232H152V246H168V340H42Z'
  const lights='<path d="M280 224h6m6 0h6m6 0h6m6 0h6" stroke="#dcdfef" stroke-width="4"/>'
  switch(model){
    case 'Xbox':
      return pair('M300 28H228V46H236V54H244V62H252V70H260V78H276V89H300Z','#262834')+
        '<path d="M284 49H316" stroke="var(--left)" stroke-width="4"/>'+
        pair('M60 266H80V294H88V306H98V314H118V306H128V297H137V288H145V279H153V270H161V261H169V252H177V243H185V235H300V350H60Z','#292b35')+
        pair('M118 350V326H128V317H137V308H145V299H153V290H161V281H169V272H177V263H185V254H194V245H202V237H214V350Z',left)
    case 'Switch1':
      return pair(grips,left,right)+lights+
        pair('M56 252H78V280H86V294H96V304H110V312H136V334H56Z','#168dbd','#cc3749')
    case 'Switch2':
      return '<path d="M85 42H515V82H490V74H374V68H226V74H110V82H85Z" fill="#e5e6ee"/>'+
        pair(grips,'#30323f')+lights+
        pair('M62 232H82V266H90V286H100V298H114V304H142V326H54Z',left,right)
    case 'DS4':
      // Separate moulded end caps share the lower shell's sidewall colour.
      return pair('M80 159H94V195H86V226H72V195H80Z','var(--grip-light)')+
        pair('M56 268H76V282H90V292H118V282H134V264H144V240H152V216H160V194H170V184H210V196H240V188H272V180H300V326H56Z','var(--edge)')+
        '<g stroke="var(--ink)" stroke-width="3">'+pair('M56 264H78V273H94V280H126V273H142V264H168V324H56Z','var(--end-cap)')+'</g>'+
        pair('M56 272H72V282H84V294H96V301H121V294H134V284H144V276H164V326H56Z','var(--wall)')+
        '<path d="M238 45H362V109H238Z" fill="var(--edge)"/>'
    case 'DSE':
      // The pale grips wrap around the dark centre and meet the Fn mounts.
      return pair('M60 171H84V209H92V259H100V283H110V299H134V335H60Z','#bfcbdf')+
        pair('M300 41H239V117H222V127H212V137H202V147H192V163H182V179H172V189H162V199H152V215H144V239H136V263H128V287H120V311H110V337H300Z','#303241')+
        '<path d="M237 41V116H363V41" fill="none" stroke="var(--left)" stroke-width="4"/>'+
        pair('M118 336V311H128V287H136V263H144V239H152V229H162V221H202V229H268V219H300V336Z','#20222e')
    default:
      return pair('M54 234H74V250H82V264H94V276H106V286H122V294H142V338H54Z','var(--edge)')+
        pair('M80 272h6v6h-6zM90 282h6v6h-6zM100 292h6v6h-6z','var(--housing)')
  }
}
function padCasing(model,parts,leaders=''){
  const path=model==='input'?chassis.pad:padPath(model)
  const id='shell-'+(++shellNumber)
  const solidRim=['DS4','DSE','Xbox'].includes(model)
  // One closed silhouette prevents doubled outlines on short pixel steps.
  const outline=solidRim?id+'-rim':id
  const wall=solidRim?`<use href="#${outline}" fill="var(--wall)"/>`:
    `<g class="shell-wall">
      <use href="#${id}" y="8"/><use href="#${id}" y="4"/>
      <g stroke="none" fill="var(--wall)">
        <use href="#${id}" y="8"/><use href="#${id}" y="4"/>
      </g>
    </g>`
  return `<svg class="casing" aria-hidden="true" viewBox="0 0 600 360">
    <defs>
      <path id="${id}" d="${path}"/>
      ${solidRim?`<path id="${outline}" d="${padPath(model,8)}"/>
      <clipPath id="${id}-top"><rect width="600" height="96"/></clipPath>`:""}
      <clipPath id="${id}-clip"><use href="#${id}"/></clipPath>
    </defs>
    ${shoulderMounts(model)}
    ${wall}
    <g clip-path="url(#${id}-clip)">
      <use href="#${id}" fill="var(--housing)"/>
      ${padInlays(model)}
      <g class="shell-bevel" ${solidRim?'clip-path="url(#'+id+'-top)"':''}>
        <use href="#${id}" y="-3" stroke="var(--ink)" opacity=".19"/>
        <use href="#${id}" y="3" stroke="white" opacity=".26"/>
      </g>
    </g>
    <use href="#${outline}" class="shell-outline" fill="none"/>
    ${parts}${leaders}
    ${model==='Switch2'?`<g clip-path="url(#${id}-clip)" color="#dcdfef">${leaders}</g>`:''}
  </svg>`
}
function stickBase(id,x,y){
  const accent=id==='LS'?'--left':'--right'
  return `<g data-base="${id}" transform="translate(${x} ${y})">
      <circle r="36" fill="var(--socket)" stroke="currentColor" stroke-width="2"/>
      <circle r="32" fill="var(--socket)" stroke="var(${accent})" stroke-width="2.5"/>
      <path d="M-24 24A34 34 0 0 0 24 24" stroke="white" stroke-opacity=".36" fill="none"/>
  </g>`
}
// Active coordinate ranges from ps4.cpp and ps5_dse.cpp. These are not
// measurements in mm. Generic HID boards can supply their own surface.
const touchSurfaces={
  DS4:{shape:'rect',width:1920,height:942},
  DSE:{shape:'rect',width:1920,height:1080},
  square:{shape:'square',width:1,height:1},
  circle:{shape:'circle',width:1,height:1}
}
function touchControl(html,surface,maxWidth=116,maxHeight=66){
  const ratio=surface.shape==='rect'?surface.width/surface.height:1
  const width=Math.min(maxWidth,maxHeight*ratio)
  return html.replace('style="',`data-surface="${surface.shape}" style="width:${width}px;height:${width/ratio}px;`)
}
function ports(type){
  if(type==='鼠标')return mouse
  if(type==='键盘')return keyLayout.map(k=>k.name)
  if(type.startsWith('Switch'))return ['ZL','ZR','L','R','LS','RS','↑','←','→','↓','X','Y','A','B','−','+','截图','主页','陀螺仪',...(type==='Switch 2'?['C','GL','GR']:[])]
  if(type==='DS4'||type==='DSE')return ['L2','R2','L1','R1','LS','RS','↑','←','→','↓','△','□','○','×','Share','Options','触摸板','主页','陀螺仪',...(type==='DSE'?['背左','背右','静音','Fn左','Fn右']:[])]
  return [...buttons,"主页","分享"]
}
// Same order for the seat artwork and both sets of interactive controls.
function clusterOffsets(id,split=false){
  // Detached directions keep the same centres as the DS4 caps.
  const d=id==='face'?(split?34:31):25
  return [[0,-d],[-d,0],[d,0],[0,d]]
}
// DS4 uses its two raised circular decks as the group boundaries.
function ds4ButtonDeck(x,y){
  return `<g transform="translate(${x} ${y})" stroke="var(--deck-line)" stroke-width="1.5">
    <circle cy="4" r="51" fill="var(--socket)"/>
    <circle r="51" fill="var(--deck)"/>
    <path d="M-45 -19A49 49 0 0 1 45 -19" fill="none" stroke="var(--deck-light)" stroke-width="2"/>
  </g>`
}
// Shared geometry for the edit guide and the split/merge animation.
function faceOutline(r,flat){
  return `M-${flat} -${r}H${flat}L${r} -${flat}V${flat}L${flat} ${r}H-${flat}L-${r} ${flat}V-${flat}Z`
}
function faceSeat(x,y,id){
  const base=id?`data-base="${id}" `:''
  return `<circle ${base}class="face-seat" cx="${x}" cy="${y}" r="18" stroke="none" fill="var(--socket)"/>`
}
function clusterPlate(id,x,y,model="input"){
  const cross='M-10 -39H10L14 -35V-14H35L39 -10V10L35 14H14V35L10 39H-10L-14 35V14H-35L-39 10V-10L-35 -14H-14V-35Z'
  const base=model==='Xbox'&&id==='dpad'?'<circle r="44" fill="#292a30"/><path d="M-16 -39H16L39 -16V16L16 39H-16L-39 16V-16Z" fill="#575965"/>':''
  // Retain the original layout collision box without painting a physical plate.
  const bounds=model==='input'?'<rect x="-52" y="-52" width="104" height="108" fill="none" stroke="none"/>':''
  const seats=bounds+clusterOffsets('face').map(([a,b])=>faceSeat(a,b)).join('')
  const rocker=`<g class="rocker">
    <path d="${cross}" class="rocker-foot" fill="currentColor"/>
    <path d="${cross}" class="rocker-wall" fill="var(--key-wall)"/>
    <path d="${cross}" class="rocker-cap" fill="var(--face)"/>
  </g>`
  return '<g data-base="'+id+'" transform="translate('+x+' '+y+')" stroke="currentColor" stroke-width="2">'+base+(id==='dpad'?rocker:seats)+'</g>'
}
function ascii(){
  const canvas=$('#start canvas'),ctx=canvas.getContext('2d')
  canvas.width=1800;canvas.height=1080;ctx.translate(420,270)
  const path=new Path2D(chassis.pad)
  const points=[]
  for(let y=20;y<340;y+=7)for(let x=60;x<540;x+=5){
    const d=(a,b)=>Math.hypot(x-a,y-b)
    const shoulder=y<62&&y>34&&(Math.abs(x-165)<40||Math.abs(x-435)<40)
    if(!ctx.isPointInPath(path,x+420,y+270)&&!shoulder)continue
    const dark=d(170,151)<36||d(357,202)<36||[[432,122],[397,159],[471,161],[434,197]].some(([a,b])=>d(a,b)<16)||
      Math.abs(x-240)<36&&Math.abs(y-201)<36&&Math.min(Math.abs(x-240),Math.abs(y-201))<12||
      Math.abs(y-132)<7&&Math.abs(Math.abs(x-300)-36)<14
    const r=Math.random(),angle=Math.atan2(y-176,x-300)+1.5*(r-.5)
    points.push([x,y,dark,r,Math.cos(angle),Math.sin(angle),d(434,197)<16])
  }
  let last=-100,landing=0
  const glyphs=document.createElement('canvas')
  glyphs.width=112;glyphs.height=48
  const atlas=glyphs.getContext('2d')
  let theme
  function frame(t){
    requestAnimationFrame(frame)
    const intro=$('#scene').dataset.mode==='intro'
    if(intro)landing=0
    else if(!landing)landing=t
    if(!intro&&t-landing>800)return
    if(intro&&t-last<65)return
    const phase=intro?0:Math.min(1,Math.max(0,(t-landing)/790))
    const still=matchMedia('(prefers-reduced-motion: reduce)').matches
    const time=still?0:t
    last=t
    ctx.clearRect(-420,-270,1800,1080)
    if(theme!==document.body.dataset.palette){
      theme=document.body.dataset.palette
      const palette=getComputedStyle(document.body)
      atlas.clearRect(0,0,112,48)
      atlas.font='bold 14px Consolas,monospace'
      for(const [i,color] of [palette.getPropertyValue('--edge'),'#191820',palette.getPropertyValue('--signal')].entries()){
        atlas.fillStyle=color
        for(const [j,ch] of [...'.:+*#%@'].entries())atlas.fillText(ch,j*16,i*16+12)
      }
    }
    const colors=[getComputedStyle(document.body).getPropertyValue('--edge'),'#191820',getComputedStyle(document.body).getPropertyValue('--signal')]
    for(const [x,y,dark,r,vx,vy,accent] of points){
      const wave=Math.sin(x*.016+time*.0018+y*.02)
      const glitch=intro&&!still&&Math.sin(y*.65+time*.004)>.985
      const row=accent?2:dark?1:0
      const strength=dark?1:.62+wave*.23+r*.16
      const px=480+(x-300)*1.74+(glitch?10:0), py=(y-18)*1.6+18+Math.sin(time*.002+x*.01)*7*(1-phase)
      const u=still?0:Math.min(1,Math.max(0,(phase-r*.26)/.72))
      if(u===1)continue
      const radius=(180+400*r)*u**1.5
      ctx.globalAlpha=(1-u*u)**2
      const dx=px+vx*radius,dy=py+vy*radius
      if(strength>.78+u*.4){ctx.fillStyle=colors[row];ctx.fillRect(dx,dy-9,7,9)}
      else ctx.drawImage(glyphs,16*Math.min(6,Math.floor(strength*7)),16*row,16,16,Math.round(dx),Math.round(dy)-12,16,16)
    }
  }
  requestAnimationFrame(frame)
}
ascii()
