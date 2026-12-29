// Rebuild the offline design reference from the maintained Markdown source.
import {readFileSync,writeFileSync,existsSync} from 'node:fs'
const local = name => new URL(name,import.meta.url)
const html = s => s.replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;')
const number = i => String(i+1).padStart(2,'0')
const sections = readFileSync(local('README.md'),'utf8').replaceAll('\r','').split('\n## ').slice(1).map((block,i)=>{
  const [title,desc,table,links='']=block.trim().split('\n\n')
  const rows=table.split('\n').slice(2).map(line=>line.split('|').slice(1,-1).map(v=>html(v.trim())))
  if(rows.some(row=>row.length!==3))throw Error('Expected 3 columns in '+title)
  const shots=[...links.matchAll(/\[([^\]]+)\]\((figures\/[\w-]+\.png)\)/g)].map(([,label,path])=>{
    if(!existsSync(local(path)))throw Error('Missing '+path)
    return `<figure><a href="${path}"><img src="${path}" alt="${html(label)}"></a><figcaption>${html(label)}</figcaption></figure>`
  })
  return {title:html(title),desc:html(desc),num:number(i),rows,shots}
})
const samples = {
 '颜色跟随功能':'<div class="sample">'+[['paper','纸面'],['face','键面'],['ink','墨色'],['housing','输入'],['marker','选择'],['signal','绑定'],['memory','常用'],['fi-display','响应屏']].map(([token,name])=>`<div><i style="--swatch:var(--${token})"></i>${name}</div>`).join('')+'</div>',
 '共用控件与反馈':`<div class="demo"><div class="group" role="group" aria-label="视角键样例"><button aria-pressed="true">输入优先</button><button aria-pressed="false">行为</button><button aria-pressed="false">输出优先</button></div><button class="key" aria-pressed="false">绑定到「瞄准」</button><small>试按样例　/　不会修改配置</small></div>`
}
const doc=`<!doctype html><html lang="zh-CN"><meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>FreeInput · 全程序界面设计规范</title>
<link rel="stylesheet" href="freeinput-ui.css"><link rel="stylesheet" href="guide.css">
<main id="top"><header><div class="brand"><img src="figures/freeinput-mark.svg" alt="">FREEINPUT<i></i></div><div class="line"><a href="audit.html">逐项复核</a><a href="README.md">文字版</a><a href="freeinput-ui.css">共享样式</a></div></header>
<div class="lead"><div><span class="eyebrow">FREEINPUT　/　DESIGN SYSTEM</span><h1>全程序界面<br>设计规范</h1><p>从映射主页出发，统一每个窗口、控件和操作状态。点击图例查看实际尺寸，进入「共用控件与反馈」可以试按样例。</p></div><figure><a href="figures/home.png"><img src="figures/home.png" alt="基准画面 · 输入优先"></a></figure></div>
<nav>${sections.map(({num,title})=>`<a href="#s${num}"><b>${num}</b>${title}</a>`).join('')}</nav>
${sections.map(({num,title,desc,rows,shots})=>`<section id="s${num}"><div class="eyebrow">${num}　/　FREEINPUT</div><h2>${title}</h2><p>${desc}</p>${samples[title]??''}
${rows.map(([a,b,c])=>`<div class="rule"><strong>${a}</strong><span>${b}</span><span>${c}</span></div>`).join('\n')}
${shots.length?`<div class="pairs">${shots.join('')}</div>`:''}</section>`).join('\n')}
<footer><small>FREE TO USE.　FREE TO MODIFY.　FREE TO PLAY.</small><a href="#top">返回目录 ↑</a></footer></main>
<script>
const keys = document.querySelectorAll('.group button')
for(const key of keys) key.onclick=()=>keys.forEach(item=>item.setAttribute('aria-pressed',String(item===key)))
const bind=document.querySelector('.key')
bind.onclick=()=>{
  const active=bind.getAttribute('aria-pressed')==='false'
  bind.setAttribute('aria-pressed',String(active))
  bind.textContent=active?'解除「瞄准」':'绑定到「瞄准」'
}
</script></html>`
writeFileSync(local('index.html'),doc)
