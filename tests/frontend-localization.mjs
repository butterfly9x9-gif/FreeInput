import fs from 'node:fs';
import path from 'node:path';
import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
import localize from '../frontend/spike/localize-display.mjs';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild'),babel=require('@babel/core'),ts=require('typescript');
const bundle=await build({entryPoints:['frontend/spike/src/product/i18n.ts'],bundle:true,write:false,format:'esm',platform:'node'});
const i18n=await import('data:text/javascript;base64,'+Buffer.from(bundle.outputFiles[0].text).toString('base64'));
assert.equal(i18n.resolveLanguage('system','en-GB'),'en');assert.equal(i18n.resolveLanguage('system','zh-Hant-HK'),'zh-CN');assert.equal(i18n.resolveLanguage('system','ja-JP'),'en');assert.equal(i18n.resolveLanguage('en','zh-CN'),'en');assert.equal(i18n.resolveLanguage('zh-CN','en-US'),'zh-CN');
assert.equal(i18n.translateText('空间瞄准','en'),'Gyro Aim');assert.equal(i18n.translateText('空间瞄准','zh-CN'),'空间瞄准');
assert.equal(i18n.translateText('按键 23','en'),'Button 23');assert.equal(i18n.translateText('保存失败：MY_CODE/path','en'),'Save failed: MY_CODE/path');
assert.equal(i18n.translateText('我的自定义布局 ABC','en'),'我的自定义布局 ABC');
const en=JSON.parse(fs.readFileSync('frontend/spike/src/product/locales/en.json','utf8'));
for(const [key,value] of Object.entries(en))assert.deepEqual([...key.matchAll(/\{\d+\}/g)].map(m=>m[0]).sort(),[...value.matchAll(/\{\d+\}/g)].map(m=>m[0]).sort(),'Placeholders: '+key);
const missing=new Set(),implicit=[];
function scan(dir){for(const ent of fs.readdirSync(dir,{withFileTypes:true})){
 const file=path.join(dir,ent.name);if(ent.isDirectory()){if(!['locales','testing'].includes(ent.name))scan(file);continue}
 if(!/\.tsx?$/.test(file)||/(?:-test|^review-)/.test(ent.name))continue;
 const source=ts.createSourceFile(file,fs.readFileSync(file,'utf8'),ts.ScriptTarget.Latest,true);
 const collect=s=>{s=s.trim().replace(/\s+/g,' ');if(/[\u3400-\u9fff]/.test(s)&&en[s]===undefined)missing.add(s)};
 function visit(n){if(ts.isStringLiteral(n)||ts.isJsxText(n)||ts.isNoSubstitutionTemplateLiteral(n))collect(n.text);
 if(ts.isTemplateExpression(n))collect(n.head.text+n.templateSpans.map((s,i)=>'{'+i+'}'+s.literal.text).join(''));
 if(ts.isJsxOpeningElement(n)&&n.tagName.getText(source)==='option'&&!n.attributes.properties.some(a=>ts.isJsxAttribute(a)&&a.name.getText(source)==='value'))implicit.push(file+':'+source.getLineAndCharacterOfPosition(n.pos).line);
 ts.forEachChild(n,visit)}visit(source);
}}
scan('frontend/spike/src');assert.deepEqual([...missing],[],'All source UI messages have translations');assert.deepEqual(implicit,[],'Native option values must be explicit');
const fixture=`import React from 'react';import {renderToStaticMarkup} from 'react-dom/server';
const value='姿态',ws={draft:{name:'设置'}},custom=true;
export const html=renderToStaticMarkup(<div><h1>空间瞄准</h1><select value={value} onChange={()=>{}} aria-label="陀螺仪模式"><option value={value}>{value}</option></select><span translate="no">设置</span><b>{ws.draft.name}</b><svg><text data-translate={custom?'no':undefined}>设置</text></svg><input value="设置" readOnly placeholder="请选择"/><button data-mode="姿态" onClick={()=>value}>确认选择</button></div>);`;
const transformed=babel.transformSync(fixture,{filename:path.resolve('frontend/spike/src/product/LocaleFixture.tsx'),configFile:false,babelrc:false,parserOpts:{plugins:['jsx','typescript']},plugins:[localize]}).code;
const compiled=await build({stdin:{contents:transformed,loader:'tsx',resolveDir:path.resolve('frontend/spike')},bundle:true,write:false,platform:'node',format:'cjs',alias:{'@':path.resolve('frontend/spike/src')}});
const fixturePath=path.resolve('build/localization-fixture.cjs');fs.mkdirSync(path.dirname(fixturePath),{recursive:true});fs.writeFileSync(fixturePath,compiled.outputFiles[0].text);const {html}=require(fixturePath);
assert(html.includes('>Gyro Aim</h1>'));assert(html.includes('aria-label="Gyro mode"'));assert(html.includes('value="姿态" selected="">Gesture</option>'));
assert(html.includes('<span translate="no">设置</span>'));assert(html.includes('<b>设置</b>'));assert(html.includes('>设置</text>'));assert(html.includes('placeholder="Select"'));assert(html.includes('value="设置"'));assert(html.includes('data-mode="姿态"'));assert(html.includes('>Confirm selection</button>'));
console.log('LOCALIZATION_PASS: catalog coverage, placeholders, OS language, explicit option values, rendered labels, unchanged profile/config/user data');

