/* View-only zoom and axis-directed relative editing; parameters remain in angular-speed units. */
let activeAxis41=-1,drag41=null;
const zooms41=new Map();
function viewKey41(){const r=rigState();return r.selected+'/'+r.focus;}
function viewZoom41(){return zooms41.get(viewKey41())||1;}
const volume41=wireVolume;
wireVolume=function(ctx,project,radii,color,three,shape,opacity=1){
 if(three&&shape!=='逐轴'){drawShell(ctx,project,radii,color,opacity);return}
 if(shape!=='逐轴'){volume41(ctx,project,radii,color,three,shape,opacity);return;}
 const colors=['#fffdf7','#dad8cf','#bab9b4'],dim=three?3:2,vertices=[];
 for(let bits=0;bits<(1<<dim);bits++)vertices.push([0,1,2].map(i=>i<dim?((bits>>i&1)?1:-1)*radii[i]:0));
 ctx.save();
 // A faint face locates the volume without obscuring live signal traces.
 if(three){const face=[0,1,3,2].map(i=>project(vertices[i]));ctx.globalAlpha=opacity*.06;ctx.beginPath();face.forEach((p,i)=>i?ctx.lineTo(...p):ctx.moveTo(...p));ctx.closePath();ctx.fillStyle=color;ctx.fill();}
 for(let i=0;i<vertices.length;i++)for(let axis=0;axis<dim;axis++)if(!(i>>axis&1)){
  ctx.globalAlpha=opacity*(activeAxis41>=0&&activeAxis41!==axis?.22:1);
  paintLine(ctx,[project(vertices[i]),project(vertices[i|(1<<axis)])],color,activeAxis41===axis?2.3:1.3);
 }
 ctx.restore();
};
function pickAxis41(x,y){
 const candidates=handles6.filter(h=>h.kind==='shape');if(!candidates.length)return null;
 if(candidates.length===1){
  const h=candidates[0],dx=x-h.origin[0],dy=y-h.origin[1],len=Math.hypot(dx,dy)
  return {...h,side:1,unit:len>6?[h.unit[0]*dx/len,h.unit[0]*dy/len]:h.unit}
 }
 const nearest=candidates.find(h=>Math.hypot(x-h.x,y-h.y)<15)
 if(nearest)return {...nearest,side:1};
 // Choose the nearest projected axis line anywhere in the viewport, not just its endpoint.
 return candidates.map(h=>{const dx=x-h.origin[0],dy=y-h.origin[1],[ux,uy]=h.unit,len=Math.hypot(ux,uy),dot=(dx*ux+dy*uy)/Math.max(1,len);return {...h,side:dot<0?-1:1,distance:Math.abs(dx*uy-dy*ux)/Math.max(1,len)};}).sort((a,b)=>a.distance-b.distance)[0];
}
const bind41=bindCanvas6;
bindCanvas6=function(){bind41();const c=$('#vector-scope'),oldDown=c.onpointerdown,oldMove=c.onpointermove,oldUp=c.onpointerup,oldKey=c.onkeydown;
 activeAxis41=-1;drag41=null;
 const pos=e=>rigCanvasPoint(c,e);
 c.onpointerdown=e=>{if(e.button!==0){oldDown(e);return;}const [x,y]=pos(e),hit=pickAxis41(x,y);if(!hit){oldDown(e);return;}e.preventDefault();c.focus();checkpoint('拖动轴向阈值');drag41={...hit,x0:x,y0:y,value:readRig('stages.'+rigState().selected+'.'+hit.key)};activeAxis41=hit.axis;c.style.cursor='grabbing';editScale6=hit.scale;transition6=null;c.setPointerCapture(e.pointerId);};
 c.onpointermove=e=>{if(drag41){const [x,y]=pos(e),[ux,uy]=drag41.unit,r=rigState(),limit=thresholdMax;const delta=((x-drag41.x0)*ux+(y-drag41.y0)*uy)/Math.max(1,ux*ux+uy*uy)*drag41.scale*drag41.side*(e.shiftKey?.1:1);writeRig('stages.'+r.selected+'.'+drag41.key,Math.max(0,Math.min(limit,Math.round((drag41.value+delta)*1000)/1000)));refreshRigLive();return;}oldMove(e);const h=pickAxis41(...pos(e));activeAxis41=h?.axis??-1;c.style.cursor='crosshair';};
 const end=e=>{c.style.cursor='crosshair';if(drag41){
   saveLab();drag41=null;editScale6=0;activeAxis41=-1;if(c.hasPointerCapture(e.pointerId))c.releasePointerCapture(e.pointerId);}oldUp(e);};
 c.onpointerup=c.onpointercancel=end;c.onlostpointercapture=()=>{drag41=null;editScale6=0;activeAxis41=-1;};c.onpointerleave=()=>{if(!drag41)activeAxis41=-1;};
 c.addEventListener('wheel',e=>{e.preventDefault();if(drag41)return;const delta=e.deltaY*(e.deltaMode===1?16:e.deltaMode===2?c.clientHeight:1);zooms41.set(viewKey41(),Math.max(.0005,Math.min(100,viewZoom41()*Math.exp(-delta*.0015))));transition6=null;}, {passive:false});
 c.onkeydown=e=>{if(e.key==='0'){e.preventDefault();zooms41.delete(viewKey41());transition6=null;return;}if(['x','y','z'].includes(e.key.toLowerCase())){activeAxis41='xyz'.indexOf(e.key.toLowerCase());return;}if(e.key.startsWith('Arrow')){const h=handles6.find(h=>h.kind==='shape'&&h.axis===activeAxis41)||handles6.find(h=>h.kind==='shape');if(h){e.preventDefault();const r=rigState(),key='stages.'+r.selected+'.'+h.key,sign=['ArrowUp','ArrowRight'].includes(e.key)?1:-1;checkpoint('微调轴向阈值');writeRig(key,Math.max(0,Math.min(thresholdMax,Number((readRig(key)+sign*(e.shiftKey?.001:.01)).toFixed(3)))));refreshRigLive();return;}}oldKey(e);};
 c.setAttribute('aria-label','运动可视化：左键沿轴拖动调节，右键旋转，滚轮缩放，0 恢复缩放');
};
const render41=renderGyro;renderGyro=function(){render41();$('.scope-bottom').textContent='左键沿轴拖动 · Shift 精调 · 右键旋转 · 滚轮缩放 · 0 恢复';};