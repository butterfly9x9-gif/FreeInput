/* Mode-specific projection controls; output controls belong only to the output stage. */
const inspector18=renderRigInspector;
renderRigInspector=function(){const r=rigState();if(r.horizontalAxis18===undefined){const axes=r.plane==='横滚 + 俯仰'?[2,0]:r.plane==='偏航 + 横滚'?[1,2]:[1,0];r.horizontalAxis18=String(axes[0]);r.verticalAxis18=String(axes[1]);r.horizontalSign18=r.verticalSign18='正向'}
for(const key of ['horizontalAxis18','verticalAxis18']){if(!['0','1','2'].includes(String(r[key])))r[key]=String(Math.max(0,'XYZ'.indexOf(String(r[key])[0])));}
inspector18();if(r.selected!=='project')return;
const ins=$('#rig-inspector');
if(r.mode==='简单'){const old=ins.querySelector('[data-rig="plane"]')?.closest('.rig-select');if(old){old.outerHTML=rigSelect('horizontalAxis18','水平来源',r.horizontalAxis18,['0','1','2'])+rigSelect('horizontalSign18','水平方向',r.horizontalSign18,['正向','反向'])+rigSelect('verticalAxis18','垂直来源',r.verticalAxis18,['0','1','2'])+rigSelect('verticalSign18','垂直方向',r.verticalSign18,['正向','反向']);ins.querySelectorAll('[data-rig$="Axis18"] option').forEach(o=>{const index=+o.value;o.value=String(index);o.textContent=['X / 俯仰','Y / 偏航','Z / 横滚'][index]})}}
};
let quat18=[1,0,0,0],frameDt18=0;
const compute18=computeRig;
computeRig=function(dt){const f=compute18(dt);frameDt18=Math.max(0,Math.min(.1,dt));const omega=f.raw.map(v=>v*Math.PI),len=Math.hypot(...omega),angle=len*frameDt18/2;if(f.gate&&(rigState().playing||live()||tilt)&&len&&frameDt18){const [w,x,y,z]=quat18,[a,b,c,d]=[Math.cos(angle),...omega.map(v=>v/len*Math.sin(angle))];quat18=[w*a-x*b-y*c-z*d,w*b+x*a+y*d-z*c,w*c-x*d+y*a+z*b,w*d+x*c-y*b+z*a];const n=Math.hypot(...quat18);quat18=quat18.map(v=>v/n)}return f;};
function readings18(){const r=rigState(),f=rigFrame;if(!f||!$('#readouts18'))return;
const angular=r.selected==='raw'?f.raw:r.selected==='space'?f.space:r.selected==='project'?f.projected:r.selected==='flat'?f.flat:f.flat;
['x','y','z'].forEach((axis,i)=>{$('#axis-'+axis).textContent=(angular[i]*180).toFixed(1)});
accel6().forEach((v,i)=>{const e=$('[data-acc18="'+i+'"]');if(e)e.textContent=v.toFixed(3)});quat18.forEach((v,i)=>{const e=$('[data-q18="'+i+'"]');if(e)e.textContent=v.toFixed(4)});
$('.scope-live').textContent=({raw:'INPUT / 原始六轴',space:'PROCESSING / 三维',project:'PROJECTION / '+r.mode,flat:'PROCESSING / 二维',output:'OUTPUT / '+r.output})[r.selected];
const receipt=$('#scope-receipt');receipt.replaceChildren();const label=document.createElement('span'),val=document.createElement('b'),unit=document.createElement('small');label.textContent=r.mode==='姿态'?'姿态输出':r.output;unit.textContent='';
if(!f.gate)val.textContent='关闭';else if(r.mode==='姿态'){val.textContent=f.postureReceipt||'等待';}else if(r.output==='鼠标移动'){const xy=f.output.slice(0,2).map(v=>v*180*frameDt18*(r.counts360||12000)/360);val.textContent=xy.map(v=>v.toFixed(2)).join(' / ');unit.textContent='counts';receipt.title='每次预览更新的 X / Y 位移'}else if(r.output.includes('摇杆')){val.textContent=f.output.slice(0,2).map(v=>(v*100).toFixed(1)).join(' / ');unit.textContent='%'}else{val.textContent='IMU';}
receipt.append(label,val,unit);
}
const render18=renderGyro;
renderGyro=function(){render18();const panel=$('.scope-axis-data');panel.id='readouts18';panel.innerHTML='<div class="tele-row18 gyro18"><span>GYRO</span>'+['x','y','z'].map(k=>'<span>'+k.toUpperCase()+' <b id="axis-'+k+'">0.0</b></span>').join('')+'<small>°/s</small></div><div class="tele-row18 accel18"><span>ACCEL</span>'+['X','Y','Z'].map((k,i)=>'<span>'+k+' <b data-acc18="'+i+'">0.000</b></span>').join('')+'<small>g</small></div><div class="tele-row18 quat18" title="当前预览角速度积分姿态，W / X / Y / Z"><span>QUAT</span>'+['W','X','Y','Z'].map((k,i)=>'<span>'+k+' <b data-q18="'+i+'">—</b></span>').join('')+'</div><div id="scope-receipt"></div>';readings18();};
const draw18=drawRig;drawRig=function(now){draw18(now);if(currentPage==='gyro')readings18()};
const refresh18=refreshRigLive;refreshRigLive=function(){refresh18();readings18()};