// Pure table parsing. The capture adapter supplies positioned text, never actions.
const gameTable=(()=>{
  const clean=s=>s.normalize('NFKC').trim().replace(/\s+/g,'')
  const mouse={lmb:'左键',rmb:'右键',mmb:'中键',mouse1:'左键',mouse2:'右键',mouse3:'中键',mouse4:'侧键1',mouse5:'侧键2',
    左键:'左键',右键:'右键',中键:'中键',侧键1:'侧键1',侧键2:'侧键2',滚轮上:'滚轮上',滚轮下:'滚轮下',滚轮向上:'滚轮上',滚轮向下:'滚轮下'}
  const keys={空格:'Space',空格键:'Space',空白键:'Space',回车:'Enter',回车键:'Enter',退格:'Back',backspace:'Back',
    左shift:'Shift',右shift:'RShift',左ctrl:'Ctrl',右ctrl:'RCtrl',左alt:'Alt',右alt:'RAlt',lctrl:'Ctrl',lshift:'Shift',
    lalt:'Alt',control:'Ctrl',leftshift:'Shift',leftctrl:'Ctrl',rightctrl:'RCtrl',rightshift:'RShift',
    up:'↑',down:'↓',left:'←',right:'→',delete:'Del',escape:'Esc',capslock:'Caps',pageup:'PgUp',pagedown:'PgDn'}
  const skip=/^(行为|游戏动作|操作名称|动作名称|操作|动作|按键设置|绑定|功能|action|controls?)$/i
  function key(raw){
    const t=clean(raw).toLowerCase().replace(/\(?(?:长按|按住|hold)\)?/ig,'').replace(/^(键盘|鼠标)\/?/,'')
    if(Object.hasOwn(mouse,t))return '鼠标 / '+mouse[t]
    const k=Object.hasOwn(keys,t)?keys[t]:keyLayout.find(e=>e.name.toLowerCase()===t)?.name
    return k?'键盘 / '+k:null
  }
  function parse(cells,group='',split=0){
    const parts=split?[cells.filter(c=>c.x+c.w/2<split),cells.filter(c=>c.x+c.w/2>=split)].map(set=>({
      text:set.map(c=>c.text).join(''),score:Math.min(...set.map(c=>c.score))})):cells
    const raw=parts[0].text.trim()
    let name=raw.replace(/[（(]?(长按|按住)[)）]?|\(hold\)/ig,'').trim()
    const prefix=raw.match(/^(?:长按|按住)\s*([A-Za-z0-9]+)\s+(.+)$/)
    if(prefix)name=prefix[2].trim()
    const labels=parts.slice(1).map(c=>c.text.trim())
    if(prefix&&!labels[0])labels[0]=prefix[1]
    const out=labels.map(key)
    const none=/^(未绑定|未分配|无|[-—]+|unbound)$/i.test(labels[0]||'')
    // A dash is also a physical key. Require explicit selection to use it.
    if(none)out[0]=null
    const uncertain=none||!name||!out[0]||parts[0].score<.76||parts[1]?.score<.65||parts.length>3
    return {raw,group,cells,name,labels,out,port:out[0],none,uncertain}
  }
  function pages(shots){
    const result=[]
    let group=''
    for(const shot of shots){
      const local=[]
      for(const cells of shot.rows){
        if(!cells.length||skip.test(clean(cells[0].text)))continue
        if(cells.length===1&&!/^(?:长按|按住)/.test(cells[0].text)){
          const c=cells[0]
          if(c.x<shot.width*.46&&!key(c.text)&&!shot.split)group=c.text.trim()
          // Never lose a possible missing key. Single-column lines stay unchecked.
        }
        const row=parse(cells,group,shot.split)
        row.shot=shot
        row.token=JSON.stringify([group,row.raw,row.labels])
        row.origin=shot.index+':'+cells[0].y
        local.push(row)
      }
      let n=Math.min(result.length,local.length)
      while(n>0&&!local.slice(0,n).every((v,i)=>v.token===result[result.length-n+i].token))n--
      result.push(...local.slice(n))
    }
    return result
  }
  function directions(rows){
    const names=[/^(向前移动|前进|向前|move forward)$/i,/^(向右移动|右移|向右|move right)$/i,
      /^(向后移动|后退|向后|move backward)$/i,/^(向左移动|左移|向左|move left)$/i]
    const sets=[]
    for(const group of new Set(rows.map(r=>r.group))){
      const axes=names.map(re=>rows.filter(r=>r.group===group&&re.test(r.name)&&r.port?.startsWith('键盘 / ')&&!r.uncertain))
      if(!axes.every(list=>list.length===1))continue
      const members=axes.map(a=>a[0])
      if(new Set(members.map(r=>r.port)).size!==4)continue
      const port='键盘 / 方向组:'+members.map(r=>encodeURIComponent(r.port.slice(5))).join(',')
      sets.push({members,port})
    }
    return sets
  }
  return {key,parse,pages,directions}
})()
