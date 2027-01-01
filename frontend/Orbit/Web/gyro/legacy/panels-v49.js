/* The page uses the existing panel typography; only the two precision components retain SVG artwork. */
function card49(title,code){const c=document.createElement('section');c.className='panel-card49';c.innerHTML='<header>'+code.split(' / ')[0]+' / '+title+'</header>';return c;}
function button49(label,action,pressed){const b=document.createElement('button');b.type='button';b.className='physical49';b.textContent=label;b.onclick=action;if(pressed!==undefined)b.setAttribute('aria-pressed',pressed);return b;}
function invoke49(e){e?.dispatchEvent(new MouseEvent('click',{bubbles:true}));}
function region49(source,parent,x,y,w,h,cls=''){const items=[...source.children].filter(e=>{if(e.tagName==='defs')return false;const b=bounds48(source,e);return b.x>=x-1&&b.y>=y-1&&b.x+b.w<=x+w+1&&b.y+b.h<=y+h+1});const svg=svg47('svg',{viewBox:`${x} ${y} ${w} ${h}`,class:'component49 '+cls,'preserveAspectRatio':'xMidYMid meet'},parent);items.forEach(e=>svg.append(e));return svg;}
function number49(source,name,parent,label,unit){const input=source.querySelector('input[aria-label="'+name+'"]'),field=document.createElement('label');field.className='value49';field.innerHTML='<span>'+label+'</span><span class="value-window49"></span>';input.classList.add('number49');field.querySelector('.value-window49').append(input);if(unit){const u=document.createElement('small');u.textContent=unit;field.querySelector('.value-window49').append(u);}parent.append(field);return input;}
function nodeKnob49(source,name,parent,unit){const input=source.querySelector('input[aria-label="'+name+'"]'),host=document.createElement('div');host.className='knob-unit instrument-dial11 node-knob49';host.innerHTML=rigKnob('unused49',name,+input.value,+input.min,+input.max,unit,+input.step);const inner=host.firstElementChild;host.innerHTML=inner.innerHTML;const knob=host.querySelector('[data-knob]');knob.removeAttribute('data-knob');knob.dataset.nodeKnob49=name;const old=host.querySelector('input');input.classList.add('number49');old.replaceWith(input);parent.append(host);const update=()=>{const min=+input.min,max=+input.max,v=+input.value;knob.disabled=input.disabled||max<=min;knob.style.setProperty('--angle',(-135+(v-min)/Math.max(.000001,max-min)*270)+'deg');knob.setAttribute('aria-valuemin',min);knob.setAttribute('aria-valuemax',max);knob.setAttribute('aria-valuenow',v);host.classList.toggle('disabled49',knob.disabled)};updates47.push(update);function apply(v){input.value=Math.max(+input.min,Math.min(+input.max,v)).toFixed(3);input.dispatchEvent(new Event('change',{bubbles:true}));update();}knob.onpointerdown=e=>{if(knob.disabled)return;e.preventDefault();checkpoint('调整'+name);knob.focus();let y=e.clientY,v=+input.value;knob.setPointerCapture(e.pointerId);knob.onpointermove=ev=>{v=Math.max(+input.min,Math.min(+input.max,v+(y-ev.clientY)*(+input.max-+input.min)/240*(ev.shiftKey?.1:1)));y=ev.clientY;apply(v)};knob.onpointerup=knob.onpointercancel=()=>knob.onpointermove=null};knob.onkeydown=e=>{if(knob.disabled||!['ArrowLeft','ArrowRight','ArrowUp','ArrowDown','Home','End'].includes(e.key))return;e.preventDefault();apply(e.key==='Home'?+input.min:e.key==='End'?+input.max:+input.value+(['ArrowUp','ArrowRight'].includes(e.key)?1:-1)*(+input.step))};knob.onwheel=e=>{if(knob.disabled||document.activeElement!==knob)return;e.preventDefault();apply(+input.value+(e.deltaY<0?1:-1)*(+input.step))};}
function buildAccel49(body,source,r,ins){const m=r.stages[r.selected],off=!m.on||!m.accel||stageDisabled(r.selected);const enable=ins.querySelector('[data-rig="stages.'+r.selected+'.accel"]').closest('.hardware-toggle'),switches=ins.querySelector('.switches47'),power=switches.querySelector('.plate-power9');switches.before(power);switches.remove();const enableRow=document.createElement('div');enableRow.className='enable-row49';enableRow.append(enable);body.append(enableRow);
const range=card49('加速曲线','01 / SPEED');body.append(range);const endpoints=document.createElement('div');endpoints.className='endpoints49';range.append(endpoints);number49(source,'起始速度',endpoints,'起始速度','°/s');number49(source,'终止速度',endpoints,'终止速度','°/s');region49(source,range,17,153,524,63,'range49');
const gainGrid=document.createElement('div');gainGrid.className='gain-grid49';range.append(gainGrid);for(const [label,x,y]of [['初始倍率',32,280],['最大倍率',32,335]]){const cell=document.createElement('div');cell.className='wheel-cell49';cell.innerHTML='<label>'+label+'</label>';gainGrid.append(cell);region49(source,cell,x-2,y-2,153,33,'wheel49');}
const node=card49('内部节点','02 / NODE');body.append(node);const tabs=document.createElement('div');tabs.className='node-tabs49';const key=r.selected;for(let i=-1;i<m.nodes13.length;i++){const b=button49(i<0?'起点':String(i+1).padStart(2,'0'),()=>{node47[key]=i;renderGyro()},node47[key]===i);b.disabled=off;b.setAttribute('aria-label',i<0?'起点节点':'节点 '+(i+1));tabs.append(b)}const toolbar=document.createElement('div');toolbar.className='node-tools49';toolbar.append(tabs);for(const [text,name]of [['+','添加节点'],['−','删除当前节点']]){const original=source.querySelector('[aria-label="'+name+'"]'),b=button49(text,()=>invoke49(original));b.setAttribute('aria-label',name);b.disabled=off||original.getAttribute('aria-disabled')==='true';toolbar.append(b)}node.append(toolbar);const knobs=document.createElement('div');knobs.className='node-knobs49';node.append(knobs);nodeKnob49(source,'节点速度',knobs,'°/s');nodeKnob49(source,'节点倍率',knobs,'×');
const transition=card49('曲线操作','03 / TRANSITION'),actions=document.createElement('div')
actions.className='actions49'
transition.append(actions)
const smooth=button49('自动平滑',()=>invoke49(source.querySelector('[aria-label="自动平滑衔接"]')),m.smooth)
const reverse=button49('反转曲线',gyroAccel.reverse)
reverse.classList.add('reverse49')
reverse.title='在起止点之间交换归一化的速度和倍率'
const reset=button49('回归线性',()=>invoke49(source.querySelector('[aria-label="还原线性"]')))
reset.classList.add('reset49')
for(const b of [smooth,reverse,reset]){b.disabled=off;actions.append(b)}
body.append(transition)
for(const card of [range,node,transition])card.classList.toggle('bypassed49',off)
}
function mountModeSelector(card, select, title='空间瞄准模式', showChoices=true) {
  const options = Array.from(select.options).filter(option => !showChoices || !option.disabled);
  const current = options.findIndex(option => option.value === select.value);
  const face = document.createElement('div');
  face.className = 'mode-face52';
  const choices = document.createElement('div');
  choices.className = 'mode-choices51';
  card.append(face);
  if(showChoices) card.append(choices);
  const dial = button49('', () => dial.focus({preventScroll:true}));
  dial.className = 'mode-handle52';
  dial.innerHTML = '<i aria-hidden="true"></i>';
  dial.setAttribute('role','slider');
  dial.setAttribute('aria-label',title);
  dial.setAttribute('aria-orientation','vertical');
  dial.setAttribute('aria-valuemin','0');
  dial.setAttribute('aria-valuemax', options.length-1);
  face.append(dial);
  const angle = i => options.length === 1 ? 0 : -78 + 156*i/(options.length-1);
  const labels = options.map((option,i) => {
    const key = button49(option.text, () => commit(i, false));
    key.className = 'mode-stop52';
    key.disabled = option.disabled;
    key.title = option.title;
    const rad = angle(i)*Math.PI/180;
    key.style.left = (50+38*Math.sin(rad))+'%';
    key.style.top = (82-65*Math.cos(rad))+'px';
    key.style.setProperty('--angle',angle(i)+'deg');
    face.append(key);
    const choice = button49(option.text, () => commit(i, false, '.mode-choices51 button'));
    choice.disabled = option.disabled;
    choices.append(choice);
    return [key, choice];
  });
  function preview(index) {
    dial.style.setProperty('--angle',angle(index)+'deg');
    dial.setAttribute('aria-valuenow',index);
    dial.setAttribute('aria-valuetext',options[index].text);
    labels.forEach((pair,i)=>pair.forEach(key=>key.setAttribute('aria-pressed',i===index)));
  }
  function commit(index,focusDial,choiceSelector='.mode-stop52') {
    if(index===current||options[index].disabled)return;
    function apply(){
      if(!card.isConnected)return;
      select.value=options[index].value;
      select.dispatchEvent(new Event('change',{bubbles:true}));
      const focusTarget = focusDial ? '.mode-handle52' : choiceSelector+'[aria-pressed=true]';
      document.querySelector(focusTarget)?.focus({preventScroll:true});
    }
    if(options[index].text==='四元数'&&typeof requestQuaternion==='function'){
      preview(current);
      requestQuaternion(apply);
    }else apply();
  }
  const clamp = i => {
    const direction = Math.sign(i-current);
    let next = Math.max(0,Math.min(options.length-1,i));
    while(next!==current && options[next].disabled) next-=direction;
    return next;
  };
  dial.onkeydown=e=>{
    const index={ArrowRight:current+1,ArrowUp:current+1,ArrowLeft:current-1,ArrowDown:current-1,Home:0,End:options.length-1}[e.key];
    if(index===undefined)return;
    e.preventDefault();
    commit(clamp(index),true);
  };
  dial.onpointerdown=e=>{
    if(!e.isPrimary||e.button!==0)return;
    e.preventDefault();
    dial.focus({preventScroll:true});
    dial.setPointerCapture(e.pointerId);
    let next=current;
    dial.onpointermove=move=>{
      const dx=move.clientX-e.clientX,dy=e.clientY-move.clientY;
      next=clamp(current+Math.round((Math.abs(dx)>Math.abs(dy)?dx:dy)/24));
      preview(next);
    };
    dial.onpointerup=()=>{dial.onpointermove=null;commit(next,true)};
    dial.onpointercancel=()=>{dial.onpointermove=null;preview(current)};
  };
  preview(current);
}
function directionControl49(source,parent,y){
  // Keep the hit region unchanged. Give the direction labels room above the track.
  const svg=region49(source,parent,360,y-17,154,43,'polarity49')
  svg.setAttribute('viewBox','360 '+(y-21)+' 154 47')
}
function buildProject49(body,source,r){const mode=card49('空间瞄准模式','01 / MODE');mode.classList.add('mode-card49');body.append(mode);mountModeSelector(mode,source.querySelector('select.menu47'));if(!['简单','四元数'].includes(r.mode))return;
const route=card49(r.mode==='四元数'?'空间算法':'投影通道','02 / ROUTING');body.append(route);
if(r.mode==='四元数'){const keys=document.createElement('div');keys.className='algorithm-keys49';for(const name of ['Gravity-Ray','AxisSpace','AxisRay']){const original=source.querySelector('[aria-label="'+name+'"]');keys.append(button49(name,()=>invoke49(original),r.algorithm===name))}route.append(keys);
  const screen=document.createElement('div')
  screen.className='projectionSource'
  screen.setAttribute('aria-label','算法来源')
  const switches=document.createElement('div')
  switches.className='projectionDirections'
  route.append(screen,switches)
  for(let i=0;i<2;i++){
    const title=i?'垂直':'水平'
    const sourceName=textAt47(source,138,316+i*42).textContent
    const value=textAt47(source,138,330+i*42).textContent
    const line=document.createElement('div')
    line.title=sourceName
    const axis=document.createElement('span')
    axis.textContent=i?'V':'H'
    const reading=document.createElement('b')
    reading.textContent=value
    line.append(axis,reading)
    screen.append(line)
    const direction=document.createElement('div')
    direction.innerHTML='<label>'+title+'方向</label>'
    switches.append(direction)
    directionControl49(source,direction,317+i*42)
  }
  return
}
const routeHeader=route.querySelector('header')
routeHeader.textContent='投影通道'
const swap=document.createElement('button')
swap.type='button'
swap.className='swapAxes'
swap.innerHTML='<svg aria-hidden="true" viewBox="0 0 16 16" width="16" height="16" fill="currentColor"><path d="M1 4h10V1h2v2h2v3h-2v2h-2V6H1zM15 12H5v3H3v-2H1v-3h2V8h2v2h10z"/></svg>交换轴'
swap.title='交换水平与垂直的输入轴，保留各自的方向'
swap.disabled=+r.horizontalAxis18===+r.verticalAxis18
swap.onclick=()=>{
  changed47(()=>{[r.horizontalAxis18,r.verticalAxis18]=[r.verticalAxis18,r.horizontalAxis18]})
  renderGyro()
}
routeHeader.append(swap)
const channels=['水平','垂直']
const axes=[+r.horizontalAxis18,+r.verticalAxis18]
for(const [i,axis] of channels.entries()){
  const row=document.createElement('div')
  row.className='route-row49'
  const src=document.createElement('div')
  src.className='source-cell49'
  src.innerHTML='<label>'+axis+'输入轴</label>'
  const keys=document.createElement('div')
  keys.className='source-keys49'
  for(const [j,name] of [...'XYZ'].entries()){
    const label=axis+'来源 '+name
    const original=source.querySelector('[aria-label="'+label+'"]')
    const key=button49(name,()=>invoke49(original),axes[i]===j)
    // Keep legacy same-axis assignments intact until the player changes a channel.
    if(axes[1-i]===j&&axes[i]!==j){
      key.disabled=true
      key.title=name+' 轴已用于'+channels[1-i]+'，可点「交换轴」对调'
    }
    key.setAttribute('aria-label',label)
    keys.append(key)
  }
  src.append(keys)
  const direction=document.createElement('div')
  direction.className='direction49'
  direction.innerHTML='<label>方向</label>'
  row.append(src,direction)
  route.append(row)
  directionControl49(source,direction,226+i*50)
}
}
const render49base=renderBefore48;renderGyro=function(){updates47=[];observer48?.disconnect();render49base();const r=rigState(),ins=$('#rig-inspector'),body=ins.querySelector('.controlbody9'),source=body.querySelector('.art47'),instrument=ins.closest('.instrument');instrument?.classList.remove('reference-room48','reference-stack48');ins.classList.remove('room48','panels49');if(!source||!ins.classList.contains('replica47'))return;ins.classList.add('panels49');const retained=body.querySelector('.retained47'),old=source.parentElement;body.append(old);if(r.selected==='project')buildProject49(body,source,r);else buildAccel49(body,source,r,ins);old.hidden=true;old.classList.add('stash49');updates47.forEach(update=>update());};