// Collect the installed, locked production dependency notices. Never download
// license text or substitute FreeInput's license for a dependency's own terms.
import {readFileSync,readdirSync,mkdirSync,copyFileSync,writeFileSync} from 'node:fs';
import {resolve,join,dirname} from 'node:path';
import {fileURLToPath} from 'node:url';
const root=resolve(dirname(fileURLToPath(import.meta.url)),'../frontend/spike');
const destination=resolve(process.argv[2]);
const lock=JSON.parse(readFileSync(join(root,'package-lock.json'),'utf8'));
const inventory=[];
const supplements={
  '@radix-ui/react-compose-refs@1.1.2':'radix-primitives-MIT.txt',
  'react-remove-scroll-bar@2.3.8':'react-remove-scroll-bar-MIT.txt',
};
for(const [location,entry] of Object.entries(lock.packages)) {
  if(!location || entry.dev || entry.link)continue;
  const folder=join(root,location);
  const pkg=JSON.parse(readFileSync(join(folder,'package.json'),'utf8'));
  if(pkg.version!==entry.version)throw Error(`Installed dependency differs from lock: ${location}`);
  const notices=readdirSync(folder,{withFileTypes:true}).filter(f=>f.isFile()&&/^(licen[sc]e|notice|copyright)(\.|$)/i.test(f.name));
  const supplement=supplements[`${pkg.name}@${pkg.version}`];
  if(!notices.length&&!supplement)throw Error(`Review missing license text: ${pkg.name}@${pkg.version}`);
  const relative=`${pkg.name.replaceAll('/','__')}@${pkg.version}`;
  mkdirSync(join(destination,relative),{recursive:true});
  for(const file of notices)copyFileSync(join(folder,file.name),join(destination,relative,file.name));
  if(!notices.length)copyFileSync(join(root,'../../third_party/frontend-notices',supplement),join(destination,relative,'LICENSE.txt'));
  inventory.push({name:pkg.name,version:pkg.version,license:pkg.license,source:entry.resolved,integrity:entry.integrity,notices:notices.length?notices.map(f=>`${relative}/${f.name}`):[`${relative}/LICENSE.txt`]});
}
writeFileSync(join(destination,'inventory.json'),JSON.stringify(inventory,null,2)+'\n');
console.log(`FRONTEND_NOTICES_PASS packages=${inventory.length}`);
