import type {Relation} from './RelationNavigator';
export function groupRelations(relations:Relation[],inputSide:boolean){
 const groups=new Map<string,{key:string;region:'direction'|'ring'|null;rows:Relation[]}>();
 for(const r of relations){
  const region=r.b.directionSector!==undefined?'direction':r.b.ringSector!==undefined?'ring':null;
  const key=region?`${region}:${r.input}`:`endpoint:${inputSide?r.input:r.b.target}`;
  const group=groups.get(key)??{key,region,rows:[]};group.rows.push(r);groups.set(key,group);
 }
 return [...groups.values()];
}
