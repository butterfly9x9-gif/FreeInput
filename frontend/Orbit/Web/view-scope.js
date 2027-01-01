// A fixed angular plane keeps the reference point still across gain changes.
// The reticle can go off scale, but its readout always shows the full output.
function createViewScope({line,label,viewGains,viewCounts,gainText}){
  const cx=166,cy=180,r=134
  const clamp=n=>Math.min(90,Math.max(-90,Math.round(n)))
  const number=n=>Number(n.toFixed(2))
  const signed=n=>(number(n)>0?'+':'')+number(n)
  let trial
  function reset(){trial=[45,-30]}
  function zero(){trial=[0,0]}
  function hit(x,y){return Math.max(Math.abs(x-cx),Math.abs(y-cy))<=r+12}
  function point(x,y,relative=false){
    trial=[clamp((relative?x:x-cx)*90/r),clamp((relative?y:y-cy)*90/r)]
  }
  function draw(path){
    const gains=viewGains(path)
    const counts=viewCounts(path,...trial)
    const angles=trial.map((n,i)=>n*gains[i])
    const over=Math.max(1,...angles.map(v=>Math.abs(v)/90))
    const [x,y]=trial.map((v,i)=>(i?cy:cx)+r*v/90)
    const [u,v]=angles.map((n,i)=>(i?cy:cx)+r*n/90/over)
    let svg=''
    for(let i=-6;i<=6;i++){
      const a=r*i/6,d=i%3?3:6
      if(!i)svg+=line(cx,cy-r,cx,cy+r,'tick')+line(cx-r,cy,cx+r,cy,'tick')
      svg+=line(cx+a,cy-d,cx+a,cy+d,'tick')+line(cx-d,cy+a,cx+d,cy+a,'tick')
    }
    svg+=label(cx,22,'上')+label(cx,347,'下')+label(11,cy+5,'左')+label(321,cy+5,'右')
    svg+=label(32,22,over>1?'超出 ±90°':'±90°','start')
    svg+=line(u,cy,u,v,'guide')+line(cx,v,u,v,'guide')+line(x,y,u,v,'guide')+scopeArt.trace([[cx,cy],[u,v]])+
      '<rect x="'+(cx-3)+'" y="'+(cy-3)+'" width="6" height="6" fill="var(--face)"/>'
    const reticle=over>1
      ?'<path transform="rotate('+(Math.atan2(u-cx,cy-v)*180/Math.PI)+')" d="M0 -12L11 9L0 4L-11 9Z"/>'
      :'<path d="M-16 -5v-11h11 M5 -16h11v11 M16 5v11H5 M-5 16H-16V5" fill="none" stroke="var(--signal)" stroke-width="4"/>'
    svg+='<g transform="translate('+u+' '+v+')" fill="var(--signal)">'+reticle+'</g>'+
      '<g data-point="motion" transform="translate('+x+' '+y+')"><rect width="14" height="14" x="-7" y="-7" fill="var(--face)" stroke="var(--ink)" stroke-width="2"/><rect x="-20" y="-20" width="40" height="40" fill="transparent"/></g>'
    for(let i=0;i<2;i++){
      const top=55+159*i
      svg+=label(373,top,i?'垂直 Y':'水平 X','start','turnInput')+
        label(615,top,'× '+gainText(gains[i]),'end')+
        label(373,top+42,signed(trial[i])+'°','start','turnInput')+
        label(472,top+42,'→')+label(615,top+42,signed(angles[i])+'°','end','turnOutput')+
        label(373,top+87,signed(counts[i])+' count','start','viewCounts')
    }
    svg+=line(373,179,615,179)
    const unit=Number((path.counts/360).toFixed(3))
    return [svg,'1× 标定　1° '+(unit*360===path.counts?'=':'≈')+' '+unit+' count']
  }
  reset()
  return {draw,point,hit,reset,zero}
}
