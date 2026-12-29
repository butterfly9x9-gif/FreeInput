"""One local request. PNG in, positioned text candidates out. No file or network I/O."""
import json
import sys

import cv2
import numpy as np
from rapidocr_onnxruntime import RapidOCR

def spans(hist, gap):
    idx = np.flatnonzero(hist)
    return [(int(g[0]), int(g[-1])+1) for g in np.split(idx, np.flatnonzero(np.diff(idx)>gap)+1) if g.size]

def group_boxes(boxes):
    lines = []
    for cell in sorted(boxes, key=lambda c:c['y']+c['h']/2):
        center = cell['y']+cell['h']/2
        if not lines or abs(center-lines[-1][0]) > max(4,cell['h']*.62):
            lines.append((center,[]))
        lines[-1][1].append(cell)
    return [sorted(line,key=lambda c:c['x']) for _,line in lines]

def box(x,y,w,h,text,score):
    return dict(x=int(x),y=int(y),w=int(w),h=int(h),text=text.strip(),score=round(float(score),3))

# Recover isolated letters and keys even when the general text detector missed them.
def grid(frame):
    h,w = frame.shape[:2]
    bg = np.median(frame[::5,::5],axis=(0,1))
    mask = np.max(np.abs(frame.astype('int16')-bg),axis=2)>35
    _,labels,stats,_=cv2.connectedComponentsWithStats(mask.astype('uint8'))
    mask &= ((stats[:,2]<w*.20)&(stats[:,3]<min(150,h*.95))&(stats[:,4]>2))[labels]
    bands = spans(mask.any(axis=1),4)
    if not bands or len(bands)>128:return []
    rects=[]
    for top,bottom in bands:
        if bottom-top<6 or bottom-top>125:continue
        for left,right in spans(mask[top:bottom].any(axis=0),max(8,int((bottom-top)*.8))):
            if right-left<2:continue
            yy,_=np.where(mask[top:bottom,left:right])
            x,y=max(0,left-2),max(0,top+int(yy.min())-2)
            rects.append((x,y,min(w,right+2)-x,min(h,top+int(yy.max())+3)-y))
    return rects if len(rects)<=256 else []

def recognize(frame):
    engine=RapidOCR()
    rects=grid(frame)
    groups=[]
    if rects:
        rec,_=engine.text_recognizer([frame[y:y+h,x:x+w] for x,y,w,h in rects])
        for rect,(txt,score) in zip(rects,rec):
            # 1.2.3's CTC decoder includes a zero sentinel in the mean.
            if txt:groups.append(box(*rect,txt,score*(len(txt)+1)/len(txt)))
    lines=group_boxes(groups)
    if len([r for r in lines if 2<=len(r)<=4])>=max(1,len(lines)*.75):
        return lines
    det,_=engine(frame,text_score=0)
    cells=[]
    for coords,txt,score in det or []:
        x,y,w,h=cv2.boundingRect(np.asarray(coords,dtype=np.int32))
        if txt:cells.append(box(x,y,w,h,txt,float(score)*(len(txt)+1)/len(txt)))
    return group_boxes(cells)

if __name__=='__main__' and sys.argv[1:]==['--check']:
    from pathlib import Path
    home=Path(sys.executable).resolve().parent
    if any(not Path(p).resolve().is_relative_to(home) for p in sys.path):
        raise SystemExit('OCR imports outside the package')
    RapidOCR()  # Exercise all three local ONNX sessions, not just the wrapper.
    print('OCR runtime OK')
elif __name__=='__main__':
    img = cv2.imdecode(np.frombuffer(sys.stdin.buffer.read(),dtype=np.uint8),cv2.IMREAD_COLOR)
    print(json.dumps(recognize(img),ensure_ascii=True))
