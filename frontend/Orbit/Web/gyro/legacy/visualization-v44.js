/* Semantic stage views. Uses the prototype's existing telemetry, never claims hardware fusion. */
let planeMotion44=null,lastPlane44=null;
const axisColors44=['#fffdf7','#dad8cf','#bab9b4'];
function planeConfig44(r){return {h:+r.horizontalAxis18||0,v:+r.verticalAxis18||0,hs:r.horizontalSign18==='反向'?-1:1,vs:r.verticalSign18==='反向'?-1:1};}
function blend44(a,b,t){return a.map((n,i)=>n+(b[i]-n)*t);}
function smooth44(t){return (t=Math.max(0,Math.min(1,t)))*t*(3-2*t);}
function text44(ctx,s,x,y,color='#fffdf7'){ctx.fillStyle=color;ctx.font='11px Consolas,Microsoft YaHei';ctx.fillText(s,x,y,Math.max(20,ctx.canvas.clientWidth-x-10));}
const {drawShell,axisGlyph,referenceAxes44,arrow44}=createMotionArt((...args)=>paintLine(...args),()=>document.body.classList.contains('paired')?'#1e1d2c':'#1c1c1f')
function poly44(ctx,points,color,fill=false){paintLine(ctx,[...points,points[0]],color,1.2);if(fill){ctx.fillStyle=color+'0b';ctx.fill();}}
function frame44(ctx,project,alpha=1){ctx.save();ctx.globalAlpha=alpha;for(let i=0;i<3;i++){const a=[0,0,0],b=[0,0,0];a[i]=-.9;b[i]=.9;paintLine(ctx,[project(a),project(b)],axisColors44[i],1,[3,5]);const p=project(b);text44(ctx,'XYZ'[i],p[0]+5,p[1]-5,axisColors44[i]);}ctx.restore();}
function simplePoint44(x,y,c,w,h,now){
 const zoom=viewZoom41(),flat=[w*.5+x*Math.min(w,h)*.29*zoom,h*.5-y*Math.min(w,h)*.29*zoom];
 const spatial=(cfg)=>{const v=[0,0,0];v[cfg.h]+=x*cfg.hs;v[cfg.v]+=y*cfg.vs;return project3(v.map(n=>n*zoom),w,h);};
 if(!planeMotion44)return flat;
 const t=(now-planeMotion44.start)/1450;if(t>=1){planeMotion44=null;return flat;}
 if(t<.3)return blend44(flat,spatial(planeMotion44.from),smooth44(t/.3));
 if(t<.65)return blend44(spatial(planeMotion44.from),spatial(c),smooth44((t-.3)/.35));
 return blend44(spatial(c),flat,smooth44((t-.65)/.35));
}
const content44=drawMotionContent6;
drawMotionContent6=function(ctx,w,h,r,f,now){content44(ctx,w,h,r,f,now);if(!['raw','project'].includes(r.selected))return;handles6=[];ctx.clearRect(0,0,w,h);if(typeof textCalls7!=='undefined')textCalls7=[];
 const zoom=viewZoom41(),project=v=>project3(v.map(n=>n*zoom),w,h),o=project([0,0,0]);let caption='';
 if(r.selected==='raw'){
  const camera=v=>{const [x,y]=project(v);return [x,y-h*.03]}
  referenceAxes44(ctx,camera)
  for(const [v,limit,ink] of [[accel6(),1.25,'#ff719a'],[f.raw,1,'#fffdf7']]){
    const gain=Math.max(limit,Math.hypot(...v)),p=camera(v.map(n=>n/gain))
    arrow44(ctx,camera([0,0,0]),p,ink,3)
    ctx.fillStyle=ink;ctx.fillRect(Math.round(p[0])-4,Math.round(p[1])-4,9,9)
  }
  $('#scope-space').textContent='INPUT / 双矢量';
 }else if(r.mode==='简单'){
  caption=drawSimple45(ctx,w,h,r,f,now);
 }else if(r.mode==='穿透'){
  caption=drawPass45(ctx,w,h,r,f);
 }else if(r.mode==='姿态'){
  caption=drawGesture45(ctx,w,h,r,f);
 }else{
  const left=v=>{const p=project3(v.map(n=>n*zoom),w*.51,h*.78);return [p[0],p[1]+h*.0866]};referenceAxes44(ctx,left);
  const [qw,qx,qy,qz]=quat18,rotate=v=>{const t=[2*(qy*v[2]-qz*v[1]),2*(qz*v[0]-qx*v[2]),2*(qx*v[1]-qy*v[0])];return [v[0]+qw*t[0]+qy*t[2]-qz*t[1],v[1]+qw*t[1]+qz*t[0]-qx*t[2],v[2]+qw*t[2]+qx*t[1]-qy*t[0]]};
  for(let i=0;i<3;i++){const v=[0,0,0];v[i]=.65;arrow44(ctx,left([0,0,0]),left(rotate(v)),axisColors44[i],2);}
  const x=w*.75,y=h*.5,sz=Math.min(w*.17,h*.24),points=[[-1,-1],[1,-1],[1,1],[-1,1]].map(([a,b])=>[x+a*sz,y+b*sz]);poly44(ctx,points,'#ecebe6',true);const gain=Math.max(1,Math.hypot(...f.projected));arrow44(ctx,[x,y],[x+f.projected[0]/gain*sz,y-f.projected[1]/gain*sz],'#fffdf7',2);ctx.fillStyle='#ff719a';ctx.fillRect(x-3,y-3,7,7);arrow44(ctx,[w*.48,y],[x-sz-10,y],'#ff719a');text44(ctx,r.algorithm,x-sz,y-sz-15);caption='姿态参考 → 投影输出　·　近似预览　·　右键旋转　·　滚轮缩放';$('#scope-space').textContent='QUAT / 空间投影';
 }
 $('.scope-bottom').textContent=r.selected==='raw'?'双矢量独立缩放　·　右键旋转　·　滚轮缩放　·　0 复位':caption;
};
const morph44=morphFrame6;morphFrame6=function(ctx,c,w,h,now,dynamic){if(rigState().selected==='project'){transition6=null;return;}morph44(ctx,c,w,h,now,dynamic);};
const render44=renderGyro;renderGyro=function(){const r=rigState();if(r.selected==='project'&&r.mode==='简单'){const next=planeConfig44(r);if(lastPlane44&&JSON.stringify(lastPlane44)!==JSON.stringify(next)&&lab.settings.motion&&!matchMedia('(prefers-reduced-motion: reduce)').matches)planeMotion44={from:lastPlane44,start:performance.now()};lastPlane44=next;}else{planeMotion44=null;lastPlane44=null;}render44();};