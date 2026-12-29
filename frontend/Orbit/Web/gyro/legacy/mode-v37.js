/* Capability-aware output policy for this prototype's DSE / DS4 / Xbox fixtures. */
function panelOutputTarget(r) {
  if(r.mode==='穿透') return '虚拟 IMU';
  if(r.mode==='姿态') return '姿态动作';
  if(r.output!=='无') return r.output;
  const previous=r.rememberedOutput;
  if(previous==='虚拟 IMU' && r.mode==='四元数' && previewSupportsImu()) return previous;
  return ['鼠标移动','虚拟左摇杆','虚拟右摇杆'].includes(previous)?previous:'鼠标移动';
}
// Stages travel with each behavior. Keep their prior switches across save/load,
// including older passthrough settings that still have processing enabled.
function syncPassThrough(stage, pass) {
  if (pass) {
    stage.onBeforePass ??= stage.on
    stage.on = false
  } else if (stage.onBeforePass !== undefined) {
    stage.on = stage.onBeforePass
    delete stage.onBeforePass
  }
}
const state37=rigState;
rigState=function(){const r=state37();if(r.mode==='关闭'){r.mode='简单';r.output='无';delete r.lastOutput;}if((lab.device!=='dse'||!previewSupportsImu())&&r.mode==='穿透'){r.mode='简单';r.output='无';delete r.lastOutput;}if(r.output==='虚拟 IMU'&&!previewSupportsImu())r.output='无';if(r.mappingMuted)r.output='无';else if(r.mode==='穿透')r.output='虚拟 IMU';else if(r.mode==='姿态')r.output='姿态动作';
  syncPassThrough(r.stages.space, r.mode==='穿透')
  syncPassThrough(r.stages.flat, r.mode==='穿透')
  return r
};
const select37=rigSelect;
rigSelect=function(key,label,value,options){if(key==='mode')options=options.filter(x=>x!=='关闭'&&(x!=='穿透'||lab.device==='dse'&&previewSupportsImu())&&(x!=='四元数'||lab.device==='dse'));if(key==='output')options=options.filter(x=>x!=='虚拟 IMU'||previewSupportsImu());return select37(key,label,value,options);};
const inspector37=renderRigInspector;
renderRigInspector=function(){inspector37();const r=rigState(),ins=$('#rig-inspector');if(r.selected==='output'&&['姿态','穿透'].includes(r.mode)){ins.querySelector('[data-rig=output]')?.closest('.rig-select')?.remove();}if(r.selected==='output'&&r.output==='无'&&document.body.dataset.design!=='refined'){ins.querySelectorAll('.module-section,.posture-row4,.motion-fields').forEach(e=>{const gate=e.closest('.module-section');if(document.body.dataset.design!=='refined'||!gate?.querySelector('[data-rig=clutch]'))e.remove()});ins.querySelector('.output-receipt')?.insertAdjacentHTML('beforebegin','<p class="instrument-help">不发送陀螺仪输出。输入监测与处理参数保留，其他按键映射不受影响。</p>');}};
const errors37=motionErrors;motionErrors=function(){return rigState().output==='无'?[]:errors37();};
const readings37=readings18;readings18=function(){readings37();if(rigState().output==='无'){const receipt=$('#scope-receipt');if(receipt?.querySelector('span')){receipt.querySelector('span').textContent='输出';receipt.querySelector('b').textContent='无';receipt.querySelector('small').textContent='';}const out=$('#rig-final-output');if(out)out.textContent='无 / 不输出';}};

