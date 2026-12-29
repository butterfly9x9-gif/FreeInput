/* Multi-knot prototype response; independent of the production aim schema. */
function nodes13(m){m.nodes13??=m.midpoint?[{x:m.pointX,y:m.pointY}]:[];return [{x:0,y:0},...m.nodes13,{x:1,y:1}];}


const render13=renderGyro;
renderGyro=function(){const r=rigState();Object.values(r.stages).forEach(nodes13);render13();const ins=$('#rig-inspector');ins.querySelector('.plate-mark9')?.remove();if(r.selected==='raw')ins.querySelector('h2').textContent='原始六轴';
const rack=$('.rack-path');rack.dataset.terminal='PROCESS / 输入 → 处理 → 输出';
$$('.path-join').forEach(el=>{el.innerHTML='<svg viewBox="0 0 7 7" aria-hidden="true"><path d="M3 0h1v1H3zM4 1h1v1H4zM5 2h1v1H5zM0 3h7v1H0zM5 4h1v1H5zM4 5h1v1H4zM3 6h1v1H3z" fill="currentColor"/></svg>'});
if(!['space','flat'].includes(r.selected)||r.focus!=='accel')return;const m=r.stages[r.selected],prefix='stages.'+r.selected;
$('#motion-mid').textContent='＋ 添加节点';$('#motion-mid').onclick=()=>{checkpoint('添加加速节点');const p=nodes13(m);let j=0;for(let i=1;i<p.length-1;i++)if(p[i+1].x-p[i].x>p[j+1].x-p[j].x)j=i;const x=(p[j].x+p[j+1].x)/2,y=motionAccel(m,x);m.nodes13.splice(j,0,{x,y});saveLab();renderGyro()};
$('#motion-linear').onclick=()=>{checkpoint('还原加速线性');m.nodes13=[];m.inverseCurve=false;m.midpoint=false;m.smooth=false;saveLab();renderGyro()};
ins.querySelectorAll('[data-rig$="pointX"],[data-rig$="pointY"]').forEach(e=>e.closest('.motion-fields')?.remove());
const editor=document.createElement('section');editor.className='curve-editor13';editor.innerHTML='<header><b>曲线节点 / '+m.nodes13.length+'</b><small>位置与倍率按加速区间归一化</small></header>'+m.nodes13.map((n,i)=>`<div class="node13"><b>节点 ${i+1}</b><label>位置 %<input type="number" min="0.0001" max="99.9999" step="0.1" value="${+(n.x*100).toFixed(4)}" data-node13="${i}" data-axis13="x"></label><label>倍率位置 %<input type="number" min="0" max="100" step="0.1" value="${+(n.y*100).toFixed(4)}" data-node13="${i}" data-axis13="y"></label><button class="plain" data-remove13="${i}" aria-label="删除节点${i+1}">×</button></div>`).join('');
ins.querySelector('.motion-actions').after(editor);editor.querySelectorAll('.knob-unit').forEach(el=>el.classList.add('instrument-dial11'));
if(m.smooth)editor.querySelectorAll('[data-knob], [data-rig]').forEach(el=>el.disabled=true);
editor.querySelectorAll('[data-node13]').forEach(el=>{el.onchange=()=>{checkpoint('加速节点参数');const i=+el.dataset.node13,axis=el.dataset.axis13,value=Number(el.value)/100;if(!Number.isFinite(value))return;const lo=axis==='x'?(m.nodes13[i-1]?.x||0)+.000001:0,hi=axis==='x'?(m.nodes13[i+1]?.x||1)-.000001:1;m.nodes13[i][axis]=Math.max(lo,Math.min(hi,value));saveLab();renderGyro()}});
editor.querySelectorAll('[data-remove13]').forEach(el=>el.onclick=()=>{checkpoint('删除加速节点');m.nodes13.splice(+el.dataset.remove13,1);saveLab();renderGyro()});
};
const refresh13=refreshRigLive;refreshRigLive=function(){refresh13();const r=rigState(),m=r.stages[r.selected];if(!m?.nodes13)return;$$('[data-node13]').forEach(el=>{if(el!==document.activeElement)el.value=+(m.nodes13[+el.dataset.node13][el.dataset.axis13]*100).toFixed(4)})};

