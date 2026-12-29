/* Same active-module maximum policy as the product compiler; no independent UI override. */
const state40=rigState;
rigState=function(){const r=state40();for(const m of Object.values(r.stages)){const limits=[];for(const [kind,enabled]of [['wdp',m.filter],['peak',m.peak]]){if(!enabled)continue;const n=Math.max(0,Math.min(100,m[kind+'Level'])),lo=Math.floor(n),hi=Math.ceil(n),u=n-lo;limits.push(motionFilterTables[kind][lo].correction_limit*(1-u)+motionFilterTables[kind][hi].correction_limit*u);}m.correction=limits.length?Math.max(...limits):.3;}return r;};

