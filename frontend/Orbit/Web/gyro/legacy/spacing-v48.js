/* Only translate complete controls; resize the enclosing plates, never their artwork. */
function bounds48(svg,e){const b=e.getBBox(),m=svg.getCTM().inverse().multiply(e.getCTM()),p=new DOMPoint(b.x,b.y).matrixTransform(m),q=new DOMPoint(b.x+b.width,b.y+b.height).matrixTransform(m);return {x:Math.min(p.x,q.x),y:Math.min(p.y,q.y),w:Math.abs(q.x-p.x),h:Math.abs(q.y-p.y)};}
function translate48(svg,e,x,y){if(!x&&!y)return;const g=svg47('g',{'data-spacing48':'','transform':`translate(${x} ${y})`},null);svg.insertBefore(g,e);g.append(e);}
function plate48(svg,e,dx,dy,dw,dh){e.setAttribute('x',+e.getAttribute('x')+dx);e.setAttribute('y',+e.getAttribute('y')+dy);e.setAttribute('width',+e.getAttribute('width')+dw);e.setAttribute('height',+e.getAttribute('height')+dh);if(!e.hasAttribute('stroke'))return;e.setAttribute('fill','#f8f6ee');e.setAttribute('stroke','#191820');e.setAttribute('stroke-width','1.6');const x=+e.getAttribute('x'),y=+e.getAttribute('y'),w=+e.getAttribute('width'),h=+e.getAttribute('height');const g=svg47('g',{'pointer-events':'none','data-bevel48':''},null);svg.insertBefore(g,e.nextSibling);svg47('path',{d:`M${x+1.5} ${y+h-2} V${y+1.5} H${x+w-2}`,fill:'none',stroke:'#fffdf0','stroke-width':1},g);svg47('path',{d:`M${x+2} ${y+h-2} H${x+w-2} V${y+2}`,fill:'none',stroke:'#afb29f','stroke-width':2},g);}
function projectSpace48(svg,r){const quat=r.mode==='四元数',simple=r.mode==='简单';for(const e of [...svg.children]){const b=bounds48(svg,e),y=b.y;
 if(e.tagName==='rect'&&+e.getAttribute('width')===508){if(y<150)plate48(svg,e,0,0,0,20);else if(quat&&y<250)plate48(svg,e,0,40,0,26);else plate48(svg,e,0,quat?86:40,0,42);continue;}
 if(y<150){translate48(svg,e,0,10);continue;}
 if(quat&&y<250){translate48(svg,e,0,y<185?48:56);continue;}
 const top=quat?253:155,base=quat?86:40;
 if(e.tagName==='path'&&e.getAttribute('d').startsWith('M107 ')){e.setAttribute('d',quat?`M107 ${303+base+14} V${385+base+30} M348 ${303+base+14} V${385+base+30} M36 ${343+base+22} H518`:`M107 ${208+base+14} V${302+base+30} M348 ${208+base+14} V${302+base+30} M36 ${255+base+22} H518`);continue;}
 let extra=y<top+32?8:y<top+50?12:y<(quat?343:255)?16:32;translate48(svg,e,0,base+extra);
 }svg.setAttribute('viewBox',`0 71 560 ${quat?456:simple?330:100}`);}
function accelerationSpace48(svg){for(const e of [...svg.children]){const b=bounds48(svg,e),x=b.x,y=b.y;const w=+e.getAttribute('width');
 if(e.tagName==='rect'&&[514,184,318].includes(w)){
 if(y<230)plate48(svg,e,0,0,40,42);else if(y<380)plate48(svg,e,w===318?10:0,64,w===318?30:0,72);else plate48(svg,e,0,154,40,24);continue;}
 if(y<230){translate48(svg,e,20,y<128?8:y<153?20:30);continue;}
 if(e.tagName==='path'&&e.getAttribute('d')==='M32 260 H192 M32 315 H192'){e.setAttribute('d','M32 332 H192 M32 417 H192');continue;}if(y<380){const right=x>=210;let extra;if(right)extra=y<265?8:y<300?24:y<330?38:54;else extra=y<265?8:y<310?28:54;translate48(svg,e,right?10:0,64+extra);continue;}
 translate48(svg,e,20,166);
 }svg.setAttribute('viewBox','0 88 600 548');}
let observer48;
const renderBefore48=renderGyro;renderGyro=function(){renderBefore48();const ins=$('#rig-inspector'),r=rigState(),svg=ins.querySelector('.art47'),instrument=ins.closest('.instrument');observer48?.disconnect();instrument?.classList.remove('reference-room48','reference-stack48');if(!svg||!ins.classList.contains('replica47'))return;ins.classList.add('room48');if(r.selected==='project')projectSpace48(svg,r);else accelerationSpace48(svg);instrument.classList.add('reference-room48');const resize=()=>instrument.classList.toggle('reference-stack48',instrument.clientWidth<1080);resize();observer48=new ResizeObserver(resize);observer48.observe(instrument);};

