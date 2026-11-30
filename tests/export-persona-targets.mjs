// Read the UI's actual target descriptors so service validation cannot silently
// drift from the controls offered to players. No copied target list lives here.
import {createRequire} from 'node:module';
import {writeFile} from 'node:fs/promises';
import {fileURLToPath} from 'node:url';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild');
const result=await build({entryPoints:[fileURLToPath(new URL('../frontend/spike/src/product/capabilities.ts',import.meta.url))],bundle:true,write:false,format:'esm',platform:'node',define:{'import.meta.env.MODE':'"production"'}});
const {outputNames,padTargets}=await import('data:text/javascript;base64,'+Buffer.from(result.outputFiles[0].text).toString('base64'));
await writeFile(process.argv[2],JSON.stringify(outputNames.map(output=>({output,targets:padTargets(output)})),null,2));
