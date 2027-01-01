function mountMotionScripts(body,r){
  document.querySelector('body > .scriptEntry')?.remove()
  const stage=r.stages[r.selected],dimension=r.selected==='space'?3:2
  if(!depthView||!stage||!parent.filterLibrary)return
  const library=parent.filterLibrary
  if(!stage.customFilters?.length){
    scriptEntry(document.body,{library,target:'gyro',dimension,notify:toast,
      add:entry=>{
        checkpoint();stage.customFilters=[entry]
        r.focus='custom';renderGyro()
      }})
    return
  }
  if(r.focus!=='custom')return
  const hint=dimension===3?'处理投影前的三轴角速度。同一阶段按列表顺序执行。':
    r.mode==='姿态'?'处理偏航与俯仰。声明支持一维的脚本还会独立处理横滚。':'处理投影后的水平与垂直角速度。同一阶段按列表顺序执行。'
  mountScriptRack(body,{library,target:'gyro',stage,dimension,hint,
    disabled:!stage.on||stageDisabled(r.selected)||r.mode==='关闭',notify:toast,begin:checkpoint,
    commit:rows=>{
      if(rows.length){stage.customFilters=rows;saveLab()}
      else{delete stage.customFilters;r.focus='dead';renderGyro()}
    }})
}
