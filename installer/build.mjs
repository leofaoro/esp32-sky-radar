import {build} from 'esbuild';
import {readFileSync, writeFileSync, mkdirSync, copyFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import {parts} from './parts.mjs';

const dir = process.argv[2];
const image = readFileSync(dir+'/Flight.ino.merged.bin');
const app = readFileSync(dir+'/Flight.ino.bin');
assert(image.subarray(0x10000,0x10000+app.length).equals(app));
const firmware = image.subarray(0,0x10000+app.length);
parts(firmware);
const site = 'build/site/';
mkdirSync(site,{recursive:true});
for(const file of ['index.html','install.html']) copyFileSync('docs/'+file,site+file);
writeFileSync(site+'sky.bin',firmware);
await build({entryPoints:['installer/flash.mjs'],bundle:true,minify:true,
  platform:'browser',target:'es2022',outfile:site+'flash.js'});
const licenses=['@espressif/esptool-js/LICENSE','esp-flasher-stub/LICENSE-MIT','atob-lite/LICENSE.md','pako/LICENSE'];
writeFileSync(site+'licenses.txt', licenses.map(file=>file+'\n'+readFileSync('installer/node_modules/'+file,'utf8')).join('\n\n'));
