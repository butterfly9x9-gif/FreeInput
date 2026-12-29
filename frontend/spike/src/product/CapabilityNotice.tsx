import type {ReactNode} from 'react';
export function CapabilityNotice({children}:{children:ReactNode}){
 return <p role="alert" className="capability-notice">{children}</p>;
}
