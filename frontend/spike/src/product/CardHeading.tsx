import type {ReactNode} from 'react';
// One functional title per card; selected objects and explanatory text are secondary.
export function CardHeading({title,value,description,action}:{title:string;value?:ReactNode;description?:ReactNode;action?:ReactNode}){
 return <header className="card-heading"><div><h2 className="card-title">{title}</h2>{value&&<div className="card-value">{value}</div>}{description&&<p className="card-description">{description}</p>}</div>{action&&<div className="card-heading-action">{action}</div>}</header>;
}
