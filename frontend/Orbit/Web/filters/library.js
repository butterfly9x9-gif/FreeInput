// One picker for both stages and profile attachments. Source is always text.
window.filterLibrary=(()=>{
  const topic='freeinput-filters',bridge=window.chrome?.webview
  let items=[],loading
  function call(action,data={}){
    if(!bridge)return Promise.reject(Error('请在 FreeInput 桌面端打开脚本库'))
    const id=crypto.randomUUID()
    return new Promise((resolve,reject)=>{
      const done=()=>{clearTimeout(timer);bridge.removeEventListener('message',receive)}
      const receive=({data})=>{
        if(data?.type!==topic||data.id!==id)return
        done()
        if(data.error)reject(Error(data.error))
        else resolve(data.data||{})
      }
      const timer=setTimeout(()=>{done();reject(Error('脚本库未响应'))},action==='download'?300000:10000)
      bridge.addEventListener('message',receive)
      bridge.postMessage({type:topic,id,action,...data})
    })
  }
  bridge?.addEventListener('message',({data})=>{
    if(data?.type!==topic||!data.warning)return
    const frame=detail.querySelector('iframe')
    if(detail.open&&frame)frame.contentWindow.postMessage({task:'filterWarning',text:data.warning},location.origin)
    else layoutNotice(data.warning)
  })
  async function list(){
    if(!bridge)return []
    loading??=call('list').then(r=>items=r.filters).finally(()=>loading=null)
    return loading
  }
  function supports(item,target,dimension){
    return item.dimensions.includes(dimension)&&(item.targets||['gyro']).includes(target)
  }
  function refs(p){
    const result=new Set()
    function visit(value){
      if(!value||typeof value!=='object')return
      if(Array.isArray(value.customFilters))for(const v of value.customFilters)if(v?.key)result.add(v.key)
      for(const child of Object.values(value))visit(child)
    }
    visit(p)
    return [...result]
  }
  async function include(profiles){
    const keys=new Set(profiles.flatMap(refs))
    if(!keys.size)return false
    const dlg=popup('<b>随配置附带整形脚本？</b><p>附带后，对方可以查看并安装这些脚本。仅导出配置会保留整形脚本版本和调参值。</p><footer><button>仅导出配置</button><button class="primary">附带脚本</button></footer>')
    dlg.querySelectorAll('footer button').forEach((b,i)=>b.onclick=()=>dlg.close(i?'include':'omit'))
    const result=await new Promise(resolve=>dlg.addEventListener('close',()=>resolve(dlg.returnValue),{once:true}))
    return result?result==='include':null
  }
  async function attachments(files){
    if(!Array.isArray(files))return
    for(const source of files.slice(0,64)){
      if(typeof source!=='string'||source.length>65536)continue
      if(!await open({source}))break
    }
  }
  const format=`请只输出一个可保存为 .fifilter 的完整 UTF-8 文本，不要 Markdown。FreeInput Filter API 3 使用受限 Lua 5.4。文件先写 --[[ 和严格 JSON 清单，接着写 ]] 和 function process(input, state, params) ... end。
清单包含 apiVersion:3、id（英文数字、点、短横线或下划线）、name、version（字符串）、description、dimensions（数组，3 为投影前 XYZ，2 为投影后 XY，1 为姿态横滚 X，可选）。至少支持二维或三维。
stages 是非空数组，只列需要参与的阶段，每项一次。陀螺仪按 deadzone、reduction、acceleration、filter、output 顺序调用，摇杆和双轴只支持 deadzone、reduction、output。前四项分别在死区、缩减、加速、滤波前调用，即使对应内置功能关闭也可执行脚本。output 在本次整形末尾调用。
用 input.stage 判断当前阶段。每个阶段都要返回信号，条件不满足可直接 return input。需要跳过即将执行的内置处理时，设置 input.skip = true 或 input.skip = {x=true} 再 return input。只对本阶段本次采样有效，只能用当前维度的轴，output 不允许 skip。同一脚本各阶段共享 state。旧版 apiVersion:1 无 stages，陀螺仪默认在 output，摇杆在 deadzone。
input.dimension 是当前维度，input.kind 为 gyro 时，x/y/z 为角速度 °/s，仅存在当前维度的轴。input.dt 为秒。input.accel 可为 nil，否则为 x/y/z 加速度 m/s²。返回同维度的表，例如 {x=...,y=...}。每轴必须是有限数字且绝对值不超过 1000000。
targets 为 ["gyro"]（默认）或 ["stick"]，也可同时声明。摇杆和双轴组合用 stick，仅支持 dimensions:[2]。input.kind 为 stick 时 x/y 是归一化位移，右和下为正，首帧 dt 为 0，返回值限制在可用行程内。死区前读取方向校正后的坐标，死区后锁定区域判定位置，reduction 与 output 只处理输出向量。
input.controls 只读，同一设备的物理输入。sticks.left 和 sticks.right 各有 x/y（−1 到 1），triggers.left 和 triggers.right 为 0 到 1。buttons.A、buttons.up、buttons[1] 等为布尔，缺失键可能是 nil。touch 有 pressed、count、contacts[i]（从 1 起，含 x、y、id）。例如 input.controls.sticks.left.x。不可修改这些值，只返回当前信号。
只能用 Lua 语法、math 数学函数（不含随机数）和表。没有基础库、文件、网络、系统、require、print 或其他库。跨样本只用 state 表，无外部闭包变量，首帧 state 为空，支持重新初始化。每实例 384 KiB，每次最多 12000 条 VM 指令。文件上限 64 KiB。
parameters 最多 16 个。每个有 key（英文标识符）、label、type、default，可选 advanced:true。number 用 min/max/step/unit，可选 control:"slider"。toggle 传 0 或 1。choice 用 options 字符串数组，传从 0 开始的选项编号。读取 params[key]。更新必须改 version。
需要可编辑曲线时，参数示例 {"key":"response","label":"响应曲线","type":"curve","default":{"smooth":true,"nodes":[{"x":0.5,"y":0.25}]}}。固定端点 (0,0) 和 (1,1) 不写入，最多 12 个内部节点，x 严格递增，y 在 0 到 1 之间。脚本用 params.response(t) 求归一化结果，自己做进度和输出换算。
可选顶层 visualization，例如 {"type":"curve","parameter":"response","title":"输入 → 增益","scale":100,"xUnit":"%","yUnit":"×","base":1,"start":"threshold","maximum":"max_gain"}。start 和 maximum 可省，填写时须指向已声明的 number 参数，起点范围在 0 到 scale 之间且小于 scale，最大值范围不低于 base。默认横轴 0 至 scale，纵轴 base 至 base+1。scale 默认 1，base 默认 0。也支持 type 为 number、trace、vector2、vector3 或 region（parameter 指向范围 0 至 scale 内的半径数值参数）。最后一次阶段调用可在返回表附上 monitor={x=...,y=...,z=...,active=true}，按图表实际单位给出读数，x 必填，active 点亮黄点。没有图表需求可省略。`
  function open({dimension,target='gyro',chain=[],source}={}){
    const stick=target==='stick',two=dimension===2
    const exampleName=stick?'扳机精调':two?'反向增敏':'低速防抖'
    const exampleFile=stick?'stick-precision':two?'opposite-aim':'low-speed'
    const guide=format+'\n本次请使用 targets:["'+target+'"] 和 dimensions:['+(dimension||2)+']。'
    const attached=source!==undefined
    const d=popup(`<header><h2>${attached?'整形脚本':two?'自定义二维整形':'自定义三维整形'}</h2><span></span></header>
      <div class="flBody"><aside><button data-import>＋ 导入脚本</button>
        <input type="file" hidden accept=".fifilter,.lua,.txt"><h3>已安装</h3><nav></nav>
        <button data-guide>编写规范</button><button data-example>示例 · ${exampleName}</button></aside>
      <main><h3></h3><p></p><textarea spellcheck="false" aria-label="整形脚本源码"></textarea>
      <div role="status"></div><footer></footer></main></div>`)
    d.id='filterLibrary';d.classList.add('filterLibrary')
    const q=s=>d.querySelector(s),code=q('textarea'),foot=q('footer'),msg=q('[role=status]')
    const note=text=>{msg.textContent=text}
    const stageName=stick?'摇杆整形':dimension===3?'三维整形':'二维整形'
    q('header span').textContent=attached?'配置附件 · 尚未执行':stick?'摇杆 / 双轴组合':'陀螺仪'
    const guard=fn=>async()=>{
      if(d.hasAttribute('aria-busy'))return
      d.setAttribute('aria-busy','true')
      try{await fn()}catch(e){note(e.message)}
      finally{d.removeAttribute('aria-busy')}
    }
    function button(parent,label,fn,primary=false){
      const b=document.createElement('button')
      b.textContent=label;b.onclick=guard(fn)
      if(primary)b.classList.add('primary')
      parent.append(b)
      return b
    }
    function screen(title,explain,content,active){
      q('main h3').textContent=title;q('main p').textContent=explain
      code.value=content;code.readOnly=true;code.scrollTop=0
      foot.replaceChildren();note('')
      for(const b of d.querySelectorAll('aside button'))b.setAttribute('aria-pressed',String(b===active))
    }
    function nav(){
      const n=q('nav');n.replaceChildren()
      if(!items.length)n.textContent='尚未安装整形脚本'
      for(const item of [...items].sort((a,b)=>+supports(b,target,dimension)-supports(a,target,dimension))){
        const b=button(n,item.name,()=>show(item,b))
        const v=document.createElement('small');v.textContent='v'+item.version;b.append(v)
        const compatible=supports(item,target,dimension)
        b.title=compatible?item.key:'仅供其他输入或维度使用'
        b.dataset.compatible=String(compatible)
      }
    }
    let picked
    function add(item){
      if(!supports(item,target,dimension))return note('此版本不支持'+stageName)
      picked=item;d.close('add')
    }
    async function show(item,el){
      const r=await call('export',{key:item.key})
      screen(item.name+'  ·  v'+item.version,item.description||item.key,r.file,el)
      const users=db.profiles.filter(p=>refs(p).includes(item.key)).map(p=>p.name)
      note(users.length?'使用中 · '+users.join('、'):(item.targets||['gyro']).map(k=>k==='gyro'?'陀螺仪':'摇杆 / 双轴组合').join('、')+' · '+item.dimensions.map(i=>['','横滚','二维','三维'][i]).join('、'))
      button(foot,'删除',()=>{
        note((users.length?'将影响 '+users.join('、')+'。':'')+'将保留配置引用，重新安装同版本可恢复。')
        foot.replaceChildren()
        button(foot,'取消',()=>show(item,el))
        button(foot,'确认删除',async()=>{
          items=(await call('remove',{key:item.key})).filters
          nav();help();note('已删除 '+item.name+'，重新启动映射后生效')
        },true)
      })
      button(foot,'导出',async()=>{const v=await call('download',{key:item.key});if(v.name)note('已导出 '+v.name)})
      const used=chain.some(v=>v.key===item.key)
      const compatible=supports(item,target,dimension)
      const label=used?'已在本阶段':compatible?'添加到'+stageName:'本阶段不适用'
      button(foot,label,()=>add(item),true).disabled=used||!compatible
    }
    function help(){
      screen('编写规范','复制接口说明和示例给 AI，再补充你希望的整形效果。',guide,q('[data-guide]'))
      button(foot,'粘贴代码',()=>draft('','粘贴脚本代码'))
      button(foot,'复制 AI 提示词',async()=>{
        const prompt=guide+'\n示例文件\n'+await example()+'\n我的整形需求是：'
        try{await navigator.clipboard.writeText(prompt);note('已复制，粘贴给 AI 后补充需求即可')}
        catch{code.value=prompt;code.select();note('已选中全部内容，按 Ctrl+C 复制')}
      },true)
    }
    async function example(){
      const res=await fetch('filters/'+exampleFile+'.fifilter')
      if(!res.ok)throw Error('无法读取示例')
      return res.text()
    }
    function draft(text,title,example=false){
      screen(title,'仅验证你信任的源码。验证会在受限环境中试运行，安装后可单独开启。',text,example?q('[data-example]'):q('[data-import]'))
      code.readOnly=attached
      if(!text)code.focus()
      if(attached)button(foot,'跳过',()=>d.close('skip'))
      if(example)button(foot,'复制示例',async()=>{await navigator.clipboard.writeText(code.value);note('已复制')})
      button(foot,'验证并试运行',async()=>{
        const file=code.value
        const {filter}=await call('check',{file})
        if(!d.open||file!==code.value)return
        if(attached)q('header span').textContent='配置附件 · 已试运行'
        note('验证通过 · '+filter.name+'  v'+filter.version+' · '+filter.dimensions.join(' / ')+' 维')
        code.readOnly=true;foot.replaceChildren()
        button(foot,attached?'跳过':'继续编辑',()=>attached?d.close('skip'):draft(file,title,example))
        const addHere=!attached&&supports(filter,target,dimension)&&!chain.some(c=>c.key===filter.key)
        button(foot,addHere?'安装并添加':'确认安装',async()=>{
          items=(await call('install',{file})).filters
          if(addHere)add(filter)
          else if(attached)d.close('installed')
          else{nav();help();note('已安装 '+filter.name)}
        },true)
      },true)
    }
    const input=q('[type=file]')
    q('[data-guide]').onclick=guard(help)
    q('[data-example]').onclick=guard(async()=>draft(await example(),exampleName+' · 示例',true))
    q('[data-import]').onclick=guard(()=>input.click())
    input.onchange=guard(async()=>{
      const f=input.files[0];input.value=''
      if(!f)return
      if(f.size>65536)throw Error('文件超过 64 KiB')
      draft(new TextDecoder('utf-8',{fatal:true}).decode(await f.arrayBuffer()),f.name)
    })
    if(attached){q('aside').hidden=true;d.classList.add('attachment');draft(source,'配置所附整形脚本')}
    else{nav();help()}
    return new Promise(resolve=>d.addEventListener('close',()=>resolve(attached?!!d.returnValue:picked),{once:true}))
  }
  return {list,open,supports,attachments,include,get items(){return items}}
})()
