import {useId} from 'react';
export function BrandMark(){const id=useId();return <svg viewBox="0 0 256 240" className="brand-icon" aria-hidden="true"><defs><linearGradient id={id}><stop stopColor="currentColor" stopOpacity="0"/><stop offset=".35" stopColor="currentColor"/><stop offset="1" stopColor="currentColor" stopOpacity=".45"/></linearGradient></defs><path d="M73 70V55Q73 47 81 44L191 7Q206 2 206 18V220Q206 235 192 231L82 201Q73 198 73 187V182" fill="none" stroke="currentColor" strokeWidth="16" strokeLinejoin="round"/>
<path d="M5 100C36 79 50 78 78 83C95 86 108 85 119 80C103 96 87 100 68 97C41 92 23 101 5 111Z" fill={`url(#${id})`}/>
<path d="M119 164C142 146 153 150 177 143C193 138 196 127 203 124V147C186 163 156 151 119 164Z" fill={`url(#${id})`}/>
<path d="M10 139C43 119 65 124 95 108C120 95 137 65 165 66C188 64 223 83 250 102C219 89 194 84 172 88C148 91 131 117 103 131C73 145 46 144 10 163Z" fill="var(--brand-accent)"/>
<path d="M206 67V154" fill="none" stroke="currentColor" strokeWidth="16"/></svg>}
export function Brand(){return <span className="brand-wordmark"><BrandMark/><span>Free<span className="brand-input">Input</span></span></span>}
