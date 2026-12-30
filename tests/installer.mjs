import assert from 'node:assert/strict';
import {program,parts} from '../installer/parts.mjs';
const image=new Uint8Array(0x20000);
for(const offset of [0,65536]){image[offset]=0xe9;image[offset+12]=13}
image.set([0xaa,0x50],0x8000);
const data=new DataView(image.buffer);
for(const [offset,value] of [[4,0x9000],[8,0x5000],[36,0xe000],[68,0x10000],[72,0x300000]])
  data.setUint32(0x8000+offset,value,true);
let writes=0;
const loader={chip:{CHIP_NAME:'ESP32-S3'},async main(){},async writeFlash(options){
  writes++;
  assert.equal(options.eraseAll,false);
  assert.deepEqual(options.fileArray.map(p=>[p.address,p.data.length]),[[0,0x9000],[0xe000,0x12000]]);
}};
await assert.rejects(program(loader,image),/requires an ESP32-C6/);
assert.equal(writes,0);
loader.chip.CHIP_NAME='ESP32-C6';
await program(loader,image);
assert.equal(writes,1);
image[12]=0;
assert.throws(()=>parts(image),/layout/);
assert.throws(()=>parts(image.slice(0,30)),/layout/);
console.log('Installer tests passed');
