/* Capture what was displayed, not a hidden destination or accumulated transparent frames. */
let displayed8=null;
function saveDisplayed8(c){if(!displayed8)displayed8=document.createElement('canvas');if(displayed8.width!==c.width||displayed8.height!==c.height){displayed8.width=c.width;displayed8.height=c.height}const g=displayed8.getContext('2d');g.clearRect(0,0,c.width,c.height);g.drawImage(c,0,0);}
captureRig=function(){rigParticles=[];motionTransition=null;if(!displayed8||!lab.settings.motion||matchMedia('(prefers-reduced-motion: reduce)').matches){transition6=null;return}const old=document.createElement('canvas');old.width=displayed8.width;old.height=displayed8.height;old.getContext('2d').drawImage(displayed8,0,0);transition6={start:performance.now(),old,from:sample6(old),to:null,seed:Math.random()};};
const render8=renderGyro;
renderGyro=function(){render8();const r=rigState(),ins=$('#rig-inspector'),names={raw:'六轴遥测',space:'三维处理',project:'模式与投影',flat:'二维处理',output:'目标输出'},codes={raw:'01',space:'02',project:'03',flat:'04',output:'05'};
ins.querySelector('.editor-title7').innerHTML='<span class="module-led8"></span><b>运动参数</b><span>MODULE / '+codes[r.selected]+'</span>';
ins.querySelector('.cartridge-label').innerHTML='<span class="repo-path">运动 / '+names[r.selected]+'</span><b>'+names[r.selected]+'</b><small>'+({raw:'GYROSCOPE + ACCELEROMETER',space:'SPACE / 3 AXES',project:'MOTION PROJECTION',flat:'PLANE / 2 AXES',output:'OUTPUT ROUTING'}[r.selected])+'</small>';
ins.querySelector('.editor-status7').innerHTML='<span>● '+(r.selected==='raw'?'只读':'参数')+'</span><span>'+(r.selected==='raw'?'GYRO ±2000°/s · ACCEL ±4g':lab.settings.autosave?'自动保存':'手动保存')+'</span>';
const sensor=ins.querySelector('.six-axis-block');if(sensor){sensor.querySelector('header').hidden=true;sensor.querySelector('footer').hidden=true;}
const screen=$('.scope-screen');screen.insertAdjacentHTML('beforeend','<div class="ambient8" aria-hidden="true"><i class="depth8 far8"></i><i class="depth8 near8"></i><i class="scan8"></i></div>');screen.querySelector('.ambient8').style.setProperty('--phase8',(-performance.now()/1000)+'s');$('.machine-model').textContent='FI — M02 / REV.08';
};

