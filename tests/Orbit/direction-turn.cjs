// Exercise the real input editor and output instrument without sending OS input.
const {chromium}=require('playwright'),path=require('path'),fs=require('fs')
const assert=require('node:assert/strict')
const web=path.resolve(process.argv[2]),origin='https://appassets.local'
;(async()=>{
  const browser=await chromium.launch({channel:'msedge',headless:true,ignoreDefaultArgs:['--hide-scrollbars']})
  try{
    const page=await browser.newPage({viewport:{width:1444,height:928},reducedMotion:'reduce'})
    page.setDefaultTimeout(4500)
    const errors=[]
    page.on('pageerror',e=>{errors.push(e);console.error(e)})
    await page.route('**/*',route=>{
      const url=new URL(route.request().url()),file=path.resolve(web,decodeURIComponent(url.pathname.slice(1)))
      return url.origin===origin&&file.startsWith(web+path.sep)&&fs.existsSync(file)&&fs.statSync(file).isFile()
        ?route.fulfill({path:file}):route.abort()
    })
    const at=s=>page.locator(s).first(),click=s=>at(s).click()
    const shot=async name=>{
      if(process.env.FI_TURN_SHOTS){
        await page.evaluate(()=>document.activeElement?.blur())
        await page.mouse.move(20,20)
        await page.waitForTimeout(400)
        await page.screenshot({path:path.join(process.env.FI_TURN_SHOTS,name+'.png')})
      }
    }
    const change=async (el,value)=>{
      await el.fill(String(value))
      await el.press('Tab')
    }
    // Compare unscaled coordinates so window resizing can only change zoom.
    const stickFrame=()=>at('.stickFocus .buttonRig').evaluate(frame=>{
      const rect=el=>[el.offsetLeft,el.offsetTop,el.offsetWidth,el.offsetHeight]
      return [rect(frame),rect(frame.querySelector('.keyScope')),rect(frame.querySelector('.stickPlot').parentElement)]
    })
    // The same list must not reflow as its selection, count or scrollbar changes.
    const regionLayout=()=>at('.stickRack').evaluate(rack=>{
      const rect=e=>[e.offsetLeft,e.offsetTop,e.offsetWidth,e.offsetHeight]
      const list=rack.querySelector('.bandList'),rows=[...list.children].filter(e=>!e.hidden)
      return {list:rect(list),available:list.clientWidth,
        pitch:rows[0].offsetHeight,face:rect(rows[0].querySelector('.laneName')),
        uniform:rows.every((row,i)=>row.offsetTop===i*rows[0].offsetHeight&&row.offsetHeight===rows[0].offsetHeight
          &&row.querySelector('.laneName').offsetHeight===rows[0].querySelector('.laneName').offsetHeight)}
    })
    let referenceFrame,referenceList,referenceGroup
    const checkBands=async(expected=true,prefix='行程')=>{
      const panel=at('.rangeBands')
      const headings=await panel.locator('.travelScale:visible .bandEndpoint span').allTextContents()
      assert.deepEqual(headings,expected?['激活起点','激活终点','维持起点','维持终点']:[prefix+'起点',prefix+'终点'])
      assert.equal(await panel.locator('[role=switch]').getAttribute('aria-checked'),String(expected))
      assert.equal(await panel.locator('.bandNumbers > :not(.bandEndpoint)').count(),0)
      assert.deepEqual(await panel.locator('.travelScale:visible input').evaluateAll(nodes=>nodes.map(n=>n.ariaLabel)),headings)
      await page.waitForFunction(()=>{
        const list=document.querySelector('.buttonRig .bandList')
        const active=list.querySelector('.keyLane.editing').getBoundingClientRect()
        const box=list.getBoundingClientRect()
        return active.top>=box.top-1&&active.bottom<=box.bottom+1
      },null,{timeout:2000})
      const {switchBox,width,panelWidth,rows}=await panel.evaluate(el=>{
        const box=node=>{
          const r=node.getBoundingClientRect()
          return [r.left-el.getBoundingClientRect().left,r.width,r.top,r.bottom]
        }
        return {width:box(el)[1],panelWidth:el.offsetWidth,switchBox:box(el.querySelector('button')),
          rows:Array.from(el.querySelectorAll('.travelScale:not([hidden])'),row=>
            Array.from(row.querySelectorAll('.bandEndpoint span,.bandNumbers label,.range49'),box))}
      })
      assert.ok(Math.abs(switchBox[0]+switchBox[1]-width)<1)
      assert.ok(switchBox[3]<rows[0][0][2])
      for(const [start,lo,end,hi,track] of rows){
        assert.ok(start[3]<=lo[2]&&end[3]<=hi[2])
        assert.ok(lo[3]<track[2]&&hi[3]<track[2])
        assert.ok(Math.abs(lo[0])<1&&Math.abs(hi[0]+hi[1]-width)<1)
      }
      if(await page.locator('.stickRack:visible').count()){
        assert.deepEqual(await stickFrame(),referenceFrame,'the editor and preview must stay fixed')
        const expanded=await page.locator('.stickRack .directionChild').count()>0
        const current=await regionLayout()
        assert.deepEqual(current.list,referenceList.list,'opening a group must not move the list')
        assert.deepEqual(current,expanded?referenceGroup:referenceList,'stable rows within each view')
        assert.equal(await page.locator('.foldDirections').count(),expanded?1:0)
        const scale=width/panelWidth
        assert.ok((rows[0][0][2]-switchBox[3])/scale<=17,'switch must stay beside the travel controls')
        const layout=await at('.stickRack').evaluate(rack=>{
          const box=el=>el.getBoundingClientRect(),frame=box(rack.closest('.buttonRig'))
          const list=rack.querySelector('.bandList'),view=box(list)
          const controls=rack.querySelector('.keyControls')
          const parts=Array.from(controls.children).filter(n=>!n.hidden).map(box)
          const visible=Array.from(list.children).map(box)
            .filter(r=>r.height&&r.bottom>view.top+1&&r.top<view.bottom-1)
          return {
            capacity:list.clientHeight/list.querySelector('.keyLane').offsetHeight,
            wholeRows:visible.length>0&&visible.every(r=>r.top>=view.top-1&&r.bottom<=view.bottom+1),
            separate:parts.every((r,i)=>r.top>=(i?parts[i-1].bottom:view.bottom)),
            inside:frame.bottom<=innerHeight&&parts.at(-1).bottom<=frame.bottom,
            bottomGap:(frame.bottom-parts.at(-1).bottom)*rack.offsetHeight/frame.height
          }
        })
        assert.ok(layout.wholeRows&&layout.separate&&layout.inside,JSON.stringify(layout))
        assert.ok(Number.isInteger(layout.capacity)&&layout.capacity===(expanded?5:3),'show complete rows only')
        assert.ok(layout.bottomGap<=26,'controls must stay at the bottom of the rack')
      }
      if(expected){
        assert.deepEqual(rows[0].map(r=>r.slice(0,2)),rows[1].map(r=>r.slice(0,2)))
        assert.ok(rows[0][4][3]<rows[1][0][2])
      }
    }
    const axisLayout=()=>at('.axisFocus .buttonRig').evaluate(frame=>{
      const rect=e=>[e.offsetLeft,e.offsetTop,e.offsetWidth,e.offsetHeight]
      const controls=frame.querySelector('.keyControls')
      const shapes=['.keyTrace','.keyEditor','.keyScope','.bandPlot','.plotRows','.keyFoot','.keyControls','.rangeSwitch button']
      const rows=Array.from(controls.querySelectorAll('.travelScale:not([hidden]),.keyOption'))
        .map(e=>e.getBoundingClientRect()).filter(box=>box.height)
      const top=controls.querySelector('.rangeSwitch button').getBoundingClientRect().bottom
      const bottom=controls.getBoundingClientRect().bottom
      return {frame:rect(frame),areas:shapes.map(s=>rect(frame.querySelector(s))),
        listWidth:frame.querySelector('.laneName').offsetWidth,plotWidth:frame.querySelector('.bandScale').offsetWidth,
        fit:rows.length===2&&rows[0].top>=top-.5&&rows[1].top>rows[0].bottom&&rows[1].bottom<=bottom-1}
    })
    const checkAxis=async (reference,dynamic)=>{
      assert.deepEqual(await axisLayout(),reference,'changing bands must not resize the axis display')
      assert.equal(await page.locator('.keyEditor .keyOption:visible').count(),dynamic?0:1)
      await checkBands(dynamic,'范围')
    }
    // An expanded group owns the list. No unrelated range, including
    // another group, should appear there or be reachable by scrolling.
    const checkGroup=async (name,dynamic=true)=>{
      const list=at('.stickRack .bandList')
      assert.equal(await list.locator('.keyLane').count(),5)
      assert.equal(await list.locator('.groupHeader .laneName b').textContent(),name)
      assert.equal(await list.locator('.directionChild').count(),4)
      assert.equal(await list.locator('.foldDirections').getAttribute('aria-label'),'收起'+name)
      assert.ok(await list.evaluate(el=>el.scrollTop===0&&el.scrollHeight===el.clientHeight))
      await checkBands(dynamic)
    }
    const openMouse=async()=>{
      await click('#views [data-mode=out]')
      await at('#equipment .mouse7').click({button:'right'})
      await click('[data-ao=mode-angle]')
    }
    await page.goto(origin+'/index.html')
    await click('#start')
    await at('#equipment .stick[data-id="RS"]').click({button:'right',position:{x:8,y:46}})
    const range=page.locator('.bandFields input[type=number]')
    assert.equal(await page.locator('.stickRack .keyOption,.stickRack .stickXY').count(),0)
    assert.equal(await page.locator('.rawRack .rawXY output').count(),2)
    await click('.stickFlow [data-view=raw]')
    referenceFrame=await stickFrame()
    assert.deepEqual(referenceFrame[0].slice(2),[1080,614])
    await click('.stickFlow [data-view=shape]')
    assert.deepEqual(await stickFrame(),referenceFrame)
    await click('.stickFlow [data-view=raw]')
    await click('.buttonRig .keyPlay')
    await page.waitForFunction(()=>[...document.querySelectorAll('.rawXY output')].some(n=>parseFloat(n.textContent)))
    await click('.buttonRig .keyPlay')
    await click('.stickFlow [data-view=region]')
    referenceList=await regionLayout()
    assert.equal(referenceList.uniform,true)
    assert.equal(referenceList.list[3],referenceList.pitch*3)
    await checkBands(false)
    await shot('single-range')
    await change(range.nth(0),50)
    const label=at('.stickRack .laneName em')
    assert.equal(await label.textContent(),'50–100%')
    await change(range.nth(1),75)
    assert.equal(await at('.stickName').textContent(),'圆环')
    await change(range.nth(0),0)
    assert.equal(await label.textContent(),'0–75%')
    await change(range.nth(1),100)
    assert.equal(await at('.stickName').textContent(),'整体')
    const handleLo=at('.stickHandle[data-drag=lo]'),handleHi=at('.stickHandle[data-drag=hi]')
    const center=async el=>{const b=await el.boundingBox();return [b.x+b.width/2,b.y+b.height/2]}
    const lo=await center(handleLo),hi=await center(handleHi)
    await page.mouse.move(...lo)
    await page.mouse.down()
    await page.mouse.move((lo[0]+hi[0])/2,(lo[1]+hi[1])/2,{steps:8})
    await page.mouse.up()
    assert.ok(Math.abs(+await range.nth(0).inputValue()-50)<=1)
    assert.equal(await at('.stickName').textContent(),'圆环')
    await checkBands(false)
    await shot('range')
    await change(range.nth(0),90)
    await click('.rangeSwitch button')
    const hold=page.locator('.extraBand input').first()
    await change(hold,82.5)
    assert.equal(+await hold.inputValue(),82.5)
    assert.equal(await page.locator('.stickArt .holdOutline').count(),1)
    await checkBands()
    assert.match(await at('.stickGuide').textContent(),/90%.*生效.*82\.5%.*停止/)
    await shot('dynamic')
    // A hold endpoint is a different target even if it shares the same
    // contour with the entry endpoint. Drag with the real pointer path.
    const dragLimit=async(key,fraction)=>{
      const grip=at('.stickArt .holdGrip[data-drag='+key+'] rect')
      const [x,y]=await center(grip)
      const [cx,cy]=await at('.stickPlot').evaluate(el=>{
        const p=new DOMPoint().matrixTransform(el.getScreenCTM())
        return [p.x,p.y]
      })
      const before=await range.evaluateAll(nodes=>nodes.map(el=>el.valueAsNumber))
      await page.mouse.move(x,y);await page.mouse.down()
      await page.mouse.move(cx+(x-cx)*fraction,cy+(y-cy)*fraction,{steps:9})
      await page.mouse.up()
      assert.deepEqual(await range.evaluateAll(nodes=>nodes.map(el=>el.valueAsNumber)),before)
      return page.locator('.extraBand input').evaluateAll(nodes=>nodes.map(el=>el.valueAsNumber))
    }
    const [lower,upper]=await dragLimit('holdLo',.7)
    assert.ok(lower>0&&lower<75&&upper===100)
    await change(range.nth(0),50)
    await change(range.nth(1),80)
    assert.deepEqual(await dragLimit('holdHi',.5),[Math.min(lower,50),80])
    assert.deepEqual(await dragLimit('holdHi',1.4),[Math.min(lower,50),100])
    await change(range.nth(1),100)
    await change(range.nth(0),90)
    await change(hold,82.5)
    await page.keyboard.press('Escape')
    await at('#equipment .stick[data-id="RS"]').click({button:'right',position:{x:8,y:46}})
    assert.equal(+await hold.inputValue(),82.5)
    await change(range.nth(0),70)
    assert.equal(+await hold.inputValue(),70)
    await click('.rangeSwitch button')
    assert.equal(await page.locator('.stickArt .holdOutline').count(),0)
    await click('.stickAdd .addBand')
    await click('.stickChoices [data-add=eight]')
    await click('.rangeSwitch button')
    referenceGroup=await regionLayout()
    assert.equal(referenceGroup.uniform,true)
    assert.ok(referenceGroup.pitch<referenceList.pitch)
    await checkGroup('八向')
    await shot('group')
    const [groupLo]=await dragLimit('holdLo',.75)
    assert.ok(groupLo>=0&&groupLo<20)
    await change(hold,20)
    const list=at('.stickRack .bandList'),controls=at('.stickRack .keyControls')
    // Use screen coordinates, not offsets inside the scrolling element:
    // a row that is already visible must stay under the pointer.
    const selectInPlace=async selector=>{
      const row=at(selector),before=await row.boundingBox()
      const box=await list.boundingBox()
      assert.ok(before.y>=box.y-1&&before.y+before.height<=box.y+box.height+1)
      const offset=await list.evaluate(el=>el.scrollTop)
      await row.click()
      assert.equal(await row.getAttribute('aria-current'),'true')
      assert.deepEqual(await row.boundingBox(),before)
      assert.equal(await list.evaluate(el=>el.scrollTop),offset)
    }
    await selectInPlace('.directionChild .laneName')
    await checkGroup('八向')
    await click('.foldDirections')
    await checkBands()
    assert.deepEqual(await list.locator('.laneName b').allTextContents(),['70–100%','八向 · 上区'])
    await click('.groupHeader .laneName')
    await checkGroup('八向')
    assert.match(await at('.directionChild.editing b').textContent(),/^上 /)
    await selectInPlace('.groupHeader .laneName')
    await checkGroup('八向')
    const originalSize=page.viewportSize()
    await click('.directionChild .laneName')
    for(const [width,height] of [[1100,800],[1366,768],[1680,960],[1920,1080],[2560,1080]]){
      await page.setViewportSize({width,height})
      await page.waitForFunction(()=>Math.abs(parseFloat(getComputedStyle(document.querySelector('#detail')).getPropertyValue('--rig-scale'))-Math.min(innerWidth/1680,innerHeight/960))<.001)
      await checkGroup('八向')
      assert.equal(await page.locator('.stickRack .range49:visible').count(),3)
    }
    await page.setViewportSize(originalSize)
    // A dynamic ring and a folded single direction both use two scales.
    // Switch between them in a short list, then refresh and expand again.
    await click('.rangeSwitch button')
    await click('.foldDirections')
    await click('.stickAdd .addBand')
    await click('.stickChoices [data-add=sector]')
    await checkBands(false)
    await click('.keyLane:first-child .laneName')
    await change(range.nth(0),23)
    await click('.rangeSwitch button')
    await checkBands()
    const positions=()=>list.locator('.keyLane:visible').evaluateAll(rows=>
      rows.map(r=>[r.offsetLeft,r.offsetTop,r.offsetWidth,r.offsetHeight]))
    const rails=()=>controls.locator('.range49:visible').evaluateAll(tracks=>tracks.map(r=>r.getBoundingClientRect().top))
    const originalRows=await positions(),twoScales=await rails(),twoControls=await controls.boundingBox()
    assert.equal(originalRows.length,3)
    assert.equal(twoScales.length,2)
    const order=()=>list.locator('.laneName:visible b').allTextContents()
    const names=await order()
    assert.equal(names[0],'23–100%')
    await shot('ring-short')
    await page.evaluate(()=>render())
    assert.deepEqual(await order(),names)
    await click('.groupHeader .laneName')
    await selectInPlace('.directionChild .laneName')
    await checkGroup('八向',false)
    await click('.foldDirections')
    await checkBands(false)
    assert.deepEqual(await positions(),originalRows)
    assert.deepEqual(await rails(),twoScales)
    assert.deepEqual(await controls.boundingBox(),twoControls)
    await shot('direction-short')
    await click('.keyLane:first-child .laneName')
    await checkBands()
    assert.deepEqual(await positions(),originalRows)
    await click('.groupHeader .laneName')
    await click('.directionChild .laneName')
    await click('.rangeSwitch button')
    await checkGroup('八向')
    await click('.stickAdd .addBand')
    await click('.stickChoices [data-add=four]')
    await click('.rangeSwitch button')
    await checkGroup('四向')
    await selectInPlace('.directionChild:last-child .laneName')
    await checkGroup('四向')
    await click('.foldDirections')
    await checkBands()
    const scroll=()=>list.evaluate(el=>el.scrollTop)
    const bottom=await scroll()
    assert.ok(bottom>0)
    const orderBefore=await order()
    assert.equal(orderBefore.length,4)
    await shot('overview-scroll')
    await click('.groupHeader:last-child .laneName')
    await checkGroup('四向')
    assert.match(await at('.directionChild.editing b').textContent(),/^左 /)
    await page.evaluate(()=>render())
    await checkGroup('四向')
    await click('.foldDirections')
    assert.equal(await scroll(),bottom)
    assert.deepEqual(await order(),orderBefore)
    await selectInPlace('.keyLane:nth-last-child(2) .laneName')
    await checkBands(false)
    const fixed=await controls.boundingBox()
    await list.hover()
    await page.mouse.wheel(0,-220)
    await page.waitForFunction(()=>document.querySelector('.stickRack .bandList').scrollTop===0)
    assert.deepEqual(await controls.boundingBox(),fixed)
    await selectInPlace('.keyLane:first-child .laneName')
    await click('.groupHeader .laneName')
    await checkGroup('八向')
    await click('.groupHeader .removeBand')
    assert.equal(await list.locator('.foldDirections,.directionChild').count(),0)
    assert.equal(await list.locator('.groupHeader').count(),1)
    assert.equal(await list.locator('.groupHeader b').textContent(),'四向')
    await checkBands()
    await page.keyboard.press('Escape')
    await at('#equipment .travel[data-id="LT"]').click({button:'right'})
    const triggerLayout=await axisLayout()
    assert.ok(triggerLayout.fit)
    assert.equal(triggerLayout.areas[2][3],370)
    await checkAxis(triggerLayout,false)
    await change(range.nth(0),90)
    await click('.rangeSwitch button')
    await change(hold,82.5)
    await checkAxis(triggerLayout,true)
    assert.match(await at('.keyFoot span').textContent(),/90%.*生效.*82\.5%.*停止/)
    await shot('trigger')
    const push=async n=>{
      await at('#equipment .travel[data-id="LT"]').evaluate((el,x)=>el.dataset.depth=String(x),n)
      await page.waitForFunction(x=>document.querySelector('.axisValue')?.textContent===x+'%',n)
      return await page.locator('.bandLane.dynamic.inBand').count()
    }
    assert.equal(await push(85),0)
    assert.equal(await push(93),1)
    assert.equal(await push(85),1)
    assert.equal(await push(82),0)
    await push(0)
    await page.keyboard.press('Escape')
    await at('#equipment .travel[data-id="LT"]').click({button:'right'})
    assert.equal(+await hold.inputValue(),82.5)
    await checkAxis(triggerLayout,true)
    await click('.addBand')
    await checkAxis(triggerLayout,false)
    await click('.bandLane')
    await checkAxis(triggerLayout,true)
    for(let i=0;i<6;i++)await click('.addBand')
    await checkAxis(triggerLayout,false)
    await click('.rangeSwitch button')
    await checkAxis(triggerLayout,true)
    await page.keyboard.press('Escape')
    const split=async id=>{
      await at('#equipment [data-id="'+id+'"]').click({button:'middle'})
      await click('.buildTools [data-command=split]')
    }
    await split('L3')
    for(const id of ['LS X','LS X−','LS X+','LS Y']){
      if(id==='LS X−')await split('LS X')
      await at('#equipment .rail[data-id="'+id+'"]').click({button:'right'})
      const reference=await axisLayout()
      assert.ok(reference.fit)
      assert.equal(reference.areas[2][3],370)
      await checkAxis(reference,false)
      await click('.keyOption button')
      const firstBand=await range.evaluateAll(inputs=>inputs.map(e=>e.value))
      await click('.rangeSwitch button')
      await checkAxis(reference,true)
      const negative=id.endsWith('−')
      const limit=at('.dynamic .bandLimit.'+(negative?'start':'end'))
      const [x,y]=await center(limit)
      await page.mouse.move(x,y);await page.mouse.down()
      await page.mouse.move(x+(negative?-33:33),y,{steps:7});await page.mouse.up()
      const stop=+await page.locator('.extraBand input').nth(negative?0:1).inputValue()
      assert.ok(negative?stop<+firstBand[0]-10&&stop>=-100:stop>+firstBand[1]+10&&stop<=100,id+' '+stop)
      assert.deepEqual(await range.evaluateAll(inputs=>inputs.map(e=>e.value)),firstBand)
      await click('.addBand')
      await checkAxis(reference,false)
      await click('.keyLane .laneName')
      await checkAxis(reference,true)
      assert.deepEqual(await range.evaluateAll(inputs=>inputs.map(e=>e.value)),firstBand)
      await click('.rangeSwitch button')
      await checkAxis(reference,false)
      await click('.keyOption button:last-child')
      assert.deepEqual(await range.evaluateAll(inputs=>inputs.map(e=>e.valueAsNumber)),
        id.endsWith('−')?[-100,0]:id.endsWith('+')?[0,100]:[-100,100])
      await page.keyboard.press('Escape')
    }
    await openMouse()
    // Neither the rack nor the dark scope should follow the size of the
    // parameter controls. Check the mounted geometry, including the rails.
    const mouseLayout=()=>at('.analogRig').evaluate(rig=>{
      const box=el=>[el.offsetLeft,el.offsetTop,el.offsetWidth,el.offsetHeight]
      const panel=rig.querySelector('.aoParams')
      const rails=[...panel.querySelectorAll('.speedTravel')]
      const fits=panel.scrollHeight<=panel.clientHeight&&rails.every(el=>{
        const rail=el.getBoundingClientRect(),label=el.parentElement.querySelector('label').getBoundingClientRect()
        return el.clientHeight>=130&&rail.bottom<=label.top
      })
      return {frame:box(rig),scope:box(rig.querySelector('.keyScope')),plot:box(rig.querySelector('.aoPlot')),fits}
    })
    const mouseFrame=await mouseLayout()
    assert.equal(mouseFrame.frame[3],576)
    assert.ok(mouseFrame.fits)
    for(const key of ['mode-speed','route-split','route-xy','mode-fixed','mode-angle','view-turn','view-base','route-split']){
      await click('[data-ao='+key+']')
      assert.deepEqual(await mouseLayout(),mouseFrame,'mouse movement layout: '+key)
    }
    const count=at('[data-field=counts] input[type=number]')
    await change(count,3600)
    const where=(x,y)=>at('.aoPlot').evaluate((svg,[x,y])=>{
      const p=new DOMPoint(x,y).matrixTransform(svg.getScreenCTM())
      return [p.x,p.y]
    },[x,y])
    const readings=()=>page.locator('.aoPlot .viewCounts').allTextContents()
    const originPoint=()=>at('[data-point=motion]').getAttribute('transform')
    const initial=await originPoint()
    assert.deepEqual(await readings(),['+450 count','-300 count'])
    await shot('view')
    const gain=at('[data-field=scaleX] input[type=number]')
    await change(gain,2)
    assert.deepEqual(await readings(),['+900 count','-300 count'])
    assert.equal(await originPoint(),initial)
    await shot('view-split')
    await change(gain,1)
    await change(count,7200)
    assert.deepEqual(await readings(),['+900 count','-600 count'])
    await change(count,3600)
    await click('[data-ao=zero-motion]')
    assert.deepEqual(await readings(),['0 count','0 count'])
    await page.mouse.move(...await where(166,180))
    await page.mouse.down()
    await page.mouse.move(...await where(99,180),{steps:6})
    await page.mouse.up()
    assert.ok(Math.abs(parseFloat((await readings())[0])+450)<=10)
    await click('[data-ao=view-turn]')
    const time=at('[data-field=turnMs] input[type=number]')
    const expo=at('[data-field=timeExponent] input[type=number]')
    const heading=()=>at('.keyReadout output').textContent()
    const output=()=>at('.aoPlot .turnOutput').textContent()
    assert.equal(await time.inputValue(),'100')
    assert.equal(+await expo.inputValue(),0)
    assert.match(await heading(),/90°\s+100 ms/)
    await shot('turn')
    const endpoint=()=>center(at('[data-point=turnMs]'))
    const start=await endpoint()
    const [dialX,dialY]=await center(at('[data-field=timeExponent] .focusDial'))
    await page.mouse.move(dialX,dialY)
    await page.mouse.down()
    await page.mouse.move(dialX,dialY-40,{steps:5})
    await page.mouse.up()
    assert.ok(+await expo.inputValue()>0 && +await expo.inputValue()<1)
    assert.ok((await endpoint())[0]<start[0])
    await change(expo,.5)
    assert.match(await heading(),/90°\s+70.7 ms/)
    await change(expo,1)
    assert.match(await heading(),/90°\s+50 ms/)
    assert.ok((await endpoint())[0]<start[0])
    await shot('exponent')
    await page.mouse.move(...await endpoint())
    await page.mouse.down()
    await page.mouse.move(...await where(434,95),{steps:6})
    await page.mouse.up()
    assert.ok(Math.abs(+await time.inputValue()-200)<=4)
    await change(time,100)
    await page.mouse.click(...await where(213,87))
    assert.match(await heading(),/45°\s+25 ms/)
    await page.mouse.click(...await where(243,161))
    await change(expo,0)
    const handle=await at('[data-point=turnMs]').boundingBox()
    await page.mouse.move(handle.x+handle.width/2,handle.y+handle.height/2)
    await page.mouse.down()
    await page.mouse.move(...await where(350+252*2/3,126),{steps:8})
    await page.mouse.up()
    assert.ok(Math.abs(+await time.inputValue()-200)<=2)
    await click('[data-ao=trial]')
    await page.waitForFunction(()=>{
      const [angle,pct]=[...document.querySelectorAll('.aoPlot .turnOutput')].map(t=>parseFloat(t.textContent.replace('视角 ','')))
      return pct>0&&pct<100&&Math.abs(angle-.9*pct)<1.5
    })
    await at('.aoPlot .turnOutput:text-is("100%")').waitFor()
    const follow=async()=>{
      await page.mouse.move(...await where(243,161))
      await page.mouse.down()
      await page.mouse.move(...await where(139,265),{steps:6})
      await page.mouse.up()
      await at('.aoPlot .turnOutput:text-is("100%")').waitFor()
      return parseFloat((await output()).replace('视角 ',''))
    }
    assert.ok(Math.abs(await follow()-180)<=1)
    await change(time,0)
    assert.equal(await at('.followTurn').count(),0)
    assert.ok(Math.abs(await follow()-180)<=1)
    await change(expo,.75)
    await click('[data-ao=view-base]')
    assert.equal(await count.inputValue(),'3600')
    assert.equal(await at('[data-ao=route-split]').getAttribute('aria-pressed'),'true')
    await page.keyboard.press('Escape')
    await page.reload()
    await click('#start')
    await openMouse()
    await click('[data-ao=view-turn]')
    assert.equal(await time.inputValue(),'0')
    assert.equal(+await expo.inputValue(),.75)
    assert.equal(await at('.followTurn').count(),0)
    assert.deepEqual(errors,[])
    console.log('Direction turn editor passed')
  }finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1})
