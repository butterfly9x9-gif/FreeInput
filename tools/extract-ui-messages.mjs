import fs from 'node:fs';
import path from 'node:path';
import {createRequire} from 'node:module';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const ts=require('typescript');
const messages=new Set();
function scan(dir){for(const item of fs.readdirSync(dir,{withFileTypes:true})){
 const file=path.join(dir,item.name);if(item.isDirectory()){if(!['testing','locales'].includes(item.name))scan(file);continue}
 if(!/\.(tsx|ts)$/.test(file)||/(?:-test|^review-)/.test(item.name))continue;
 const source=ts.createSourceFile(file,fs.readFileSync(file,'utf8'),ts.ScriptTarget.Latest,true);
 function visit(n){if((ts.isStringLiteral(n)||ts.isNoSubstitutionTemplateLiteral(n)||ts.isJsxText(n))&&/[\u3400-\u9fff]/.test(n.text)){const s=n.text.trim().replace(/\s+/g,' ');if(s)messages.add(s)}
 if(ts.isTemplateExpression(n)){const key=n.head.text+n.templateSpans.map((s,i)=>'{'+i+'}'+s.literal.text).join('');if(/[\u3400-\u9fff]/.test(key))messages.add(key.trim().replace(/\s+/g,' '))}
 ts.forEachChild(n,visit)}visit(source);
}}
scan('frontend/spike/src');
const sorted=[...messages].sort();
if(process.argv[2])fs.writeFileSync(process.argv[2],JSON.stringify(sorted,null,2));
console.log('UI source strings:',sorted.length);

