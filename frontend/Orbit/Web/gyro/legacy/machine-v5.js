/* Machine shell and motion instrument only. Other page interiors are unchanged. */
const renderMachine5=renderGyro;
renderGyro=function(){renderMachine5();const page=$('#gyro-page'),rig=page.querySelector('.rig-workbench'),head=page.querySelector('.section-head');head.classList.add('machine-header');rig.prepend(head);head.querySelector('.folder').innerHTML='<span class="machine-index">02</span><div><b>空间瞄准</b><small>MOTION PROCESSOR</small></div>';head.insertAdjacentHTML('afterbegin','<span class="machine-fastener" aria-hidden="true">+</span>');head.insertAdjacentHTML('beforeend','<span class="machine-vents" aria-hidden="true"></span>');rig.insertAdjacentHTML('afterbegin','<div class="machine-cap"><span>FREEINPUT / MOTION UNIT</span><span>MODULE 02 ─── LOCAL SIMULATION</span></div>');
const rack=rig.querySelector('.rack-path');rack.insertAdjacentHTML('beforebegin',fiSectionLabel('处理路径'));
$$('.path-slot').forEach((slot,i)=>{slot.dataset.slot=String(i+1).padStart(2,'0');const key=slot.querySelector('[data-stage]');key.setAttribute('aria-pressed',slot.classList.contains('selected'));key.insertAdjacentHTML('beforeend','<i class="key-grip" aria-hidden="true"></i>')});
const instrument=rig.querySelector('.instrument');
if(document.body.dataset.design!=='instrument'){
  for(const [index,panel] of [...instrument.children].entries()){
    const region=document.createElement('div');
    region.className='fi-motion-region';
    panel.before(region);
    region.innerHTML=index===0?fiSectionLabel('信号显示'):fiSectionLabel('参数设置');
    region.append(panel);
  }
}
const readouts=$('.sensor-readouts');if(readouts){readouts.insertAdjacentHTML('afterbegin','<div class="sensor-heading">LIVE / 三轴角速度 <span>−180 · 0 · +180</span></div>');readouts.querySelectorAll('[data-meter]').forEach(e=>{e.parentElement.classList.add('pixel-meter');e.parentElement.insertAdjacentHTML('beforeend',Array.from({length:33},(_,i)=>`<b data-pixel="${i}" aria-hidden="true"></b>`).join(''));});readouts.insertAdjacentHTML('beforeend','<div class="sensor-scale"><span>反向</span><span>零位</span><span>正向</span></div>')}
$('.rig-caption').innerHTML='<span><i class="machine-ready"></i> 本地模拟 · 参数自动保存在当前浏览器</span><span class="machine-model">FI — M02 / REV.05</span>';};
// The data clock remains 30 Hz; presentation follows the display refresh rate.
const drawMachine5=drawRig;let machineFrame5=0;
function machineTick5(now){machineFrame5=0;if(currentPage!=='gyro'||!$('#vector-scope')||document.hidden)return;drawMachine5(now);const f=rigFrame;if(f)$$('[data-meter]').forEach(el=>{const value=f.raw[+el.dataset.meter],amount=Math.round(Math.min(1,Math.abs(value))*16);el.parentElement.querySelectorAll('[data-pixel]').forEach(p=>{const i=+p.dataset.pixel,lit=i===16||value>=0?i>=16&&i<=16+amount:i<=16&&i>=16-amount;p.classList.toggle('lit',lit);p.classList.toggle('zero',i===16)});});machineFrame5=requestAnimationFrame(machineTick5)}
drawRig=function(){if(!machineFrame5&&currentPage==='gyro')machineFrame5=requestAnimationFrame(machineTick5)};

const refreshMachine5=refreshRigLive;
refreshRigLive=function(){refreshMachine5();$('#rig-play')?.classList.toggle('pressed',rigState().playing);$('#rig-play')?.setAttribute('aria-pressed',String(rigState().playing))};
