import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import vm from 'node:vm';

const source=readFileSync('docs/index.html','utf8').split('<script>')[1].split('</script>')[0];
const fields={mode:{value:'sfo'}};
const document={getElementById:id=>fields[id]??={}};
const navigator={serial:{}};
const ctx={window:{addEventListener(){},scrollTo(){}},location:{hash:""},document,navigator,TextEncoder,TextDecoder,setTimeout,clearTimeout};
vm.runInNewContext(source,ctx);
assert.equal(fields.settings.hidden,true);
ctx.location.hash='#configure';
ctx.navigate();
assert.equal(fields.settings.hidden,false);
assert.equal(fields.start.hidden,true);
const {command,selected,addresses,airports,configure}=ctx;
const center=selected();
assert.equal(command(center,false,'AB','',true),'SET 37.621300 -122.379000 SFO KSFO 4142 -');
assert.throws(()=>command(center,false,'','',true));
assert.throws(()=>command(center,false,'AB','',false));
assert.throws(()=>command({...center,lat:91},true));
assert.match(command(center,false,'é','x'.repeat(8),false),/ c3a9 [0-9a-f]{16}$/);
const csv=process.argv[2]?readFileSync(process.argv[2],'utf8'):
  'ident,name,icao_code,iata_code,latitude_deg,longitude_deg,type\nEGLL,"London, Heathrow",EGLL,LHR,51.47,-0.46,large_airport';
for(const code of ['LHR','EGLL']){
  const airport=airports(csv,code)[0];
  assert(airport.name.includes('Heathrow'));
  assert.equal(airport.station,'EGLL');
  assert(airport.lon<0 && airport.lat>51);
}
const data=process.argv[3]?JSON.parse(readFileSync(process.argv[3],'utf8')):
  {features:[{properties:{name:'Heathrow'},geometry:{coordinates:[-0.46,51.47]}}]};
assert.match(command(addresses(data)[0],true),/^SET 51\.\d+ -0\.\d+ HOME -$/);

let replies=[],sent=[];
navigator.serial.requestPort=async()=>({
  open:async()=>{}, close:async()=>{},
  readable:{getReader:()=>({
    read:async()=>replies.length?{value:new TextEncoder().encode(replies.shift())}:{done:true},
    cancel:async()=>{},releaseLock(){}
  })},
  writable:{getWriter:()=>({write:async msg=>sent.push(new TextDecoder().decode(msg)),releaseLock(){}})}
});
const line=command(center,true);
replies=['boot\r\nSKY1 ','READY\r\n','SET OK\r\n'];
await configure(line,true);
assert.deepEqual(sent,['HELLO\n',line+'\n']);
sent=[]; replies=['SKY1 NEW\n'];
await assert.rejects(configure(line,true),/first setup/);
assert.deepEqual(sent,['HELLO\n']);
replies=['SKY1 READY\n','SET ERR\n'];
await assert.rejects(configure(line,false),/rejected/);
console.log('Setup tests passed');
