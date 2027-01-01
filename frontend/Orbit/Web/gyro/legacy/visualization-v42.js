/* Clean axes scale with the geometry; no numeric graduations. */
function drawAxes42(ctx,project,w,h,max,three){
 const colors=['#fffdf7','#dad8cf','#bab9b4'],o=project([0,0,0]),zoom=viewZoom41();
 ctx.save();ctx.font='10px Consolas';
 for(let axis=0;axis<(three?3:2);axis++){
  ctx.save();ctx.globalAlpha=activeAxis41>=0&&activeAxis41!==axis?.28:1;
  const v=[0,0,0];v[axis]=1;const p=project(v),ux=p[0]-o[0],uy=p[1]-o[1],len=Math.hypot(ux,uy);if(len<8){ctx.restore();continue;}
  const extent=sign=>Math.max(0,Math.min(1.07*zoom,ux*sign>0?(w-26-o[0])/(ux*sign):ux*sign<0?(20-o[0])/(ux*sign):Infinity,uy*sign>0?(h-36-o[1])/(uy*sign):uy*sign<0?(42-o[1])/(uy*sign):Infinity));
  const neg=extent(-1),pos=extent(1);paintLine(ctx,[[o[0]-ux*neg,o[1]-uy*neg],[o[0]+ux*pos,o[1]+uy*pos]],colors[axis],activeAxis41===axis?1.5:1,[3,5]);
  ctx.fillStyle=colors[axis];axisGlyph(ctx,axis,Math.max(10,Math.min(w-12,o[0]+ux*(pos+27/len))),Math.max(14,Math.min(h-32,o[1]+uy*(pos+27/len))));ctx.font='10px Consolas';ctx.restore();
 }
 ctx.restore();
}
function hint42(){const r=rigState(),m=r.stages[r.selected],zoom=viewZoom41();const h=handles6.find(h=>h.kind==='shape'&&h.axis===activeAxis41),uniform=m&&['球形','圆形'].includes(m.shape);const prefix=h?`${drag41?'正在调整':'沿'} ${uniform?'整体': 'XYZ'[h.axis]+' 轴'}${drag41?'':'拖动'} · ${Number(m[h.key].toFixed(3))} °/s`:'左键沿轴拖动';const el=$('.scope-bottom');if(el&&['filter','custom'].includes(r.focus))return el.textContent='滚轮缩放 · 0 复位';if(el&&r.focus==='accel')return el.textContent='拖动曲线节点 · 滚轮缩放 · 0 复位';if(el)el.textContent=`${prefix} · Shift 精调 · 滚轮缩放 · 0 复位${r.selected==="space"?" · 右键旋转":""}`;}
const content42=drawMotionContent6;drawMotionContent6=function(...args){content42(...args);hint42();};
const render42=renderGyro;renderGyro=function(){render42();$('#vector-scope').style.cursor='crosshair';hint42();};

