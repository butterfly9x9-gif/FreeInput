import type { CSSProperties, ReactNode } from "react";
export function AssetCanvas({url,box,asset,label,className="",children}:{url:string;box:readonly number[];asset:string;label:string;className?:string;children:ReactNode}) {
 const ratio=box[2]/box[3];
 return <div className={"asset-canvas "+className} data-asset={asset} style={{"--asset-ratio":ratio,aspectRatio:String(ratio)} as CSSProperties}>
   <div className="asset-ink" aria-hidden="true" style={{maskImage:`url("${url}")`,WebkitMaskImage:`url("${url}")`}}/>
   <svg viewBox={box.join(" ")} preserveAspectRatio="xMidYMid meet" className="asset-hotspots controller-art visual24" role="group" aria-label={label}>{children}</svg>
 </div>;
}
