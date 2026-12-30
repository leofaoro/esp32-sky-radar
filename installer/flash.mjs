import {ESPLoader, Transport} from '@espressif/esptool-js';
import {program,parts} from './parts.mjs';

const get=id=>document.getElementById(id);
const button=get('install'), status=get('status'), bar=get('progress');
let image;
async function prepare(){
  if(!navigator.serial){
    status.textContent='Open this page in desktop Chrome or Edge on your Mac or Windows PC.';
    return;
  }
  try{
    const response=await fetch('sky.bin',{cache:'no-store'});
    if(!response.ok)throw Error();
    image=new Uint8Array(await response.arrayBuffer());
    parts(image);
    status.textContent='Ready. Choose your board in the USB prompt.';
    button.disabled=false;
  }catch{
    status.textContent='Could not load the firmware. Check your connection and reload this page.';
  }
}
button.onclick=async()=>{
  button.disabled=true;
  let transport,installed=false;
  try{
    const port=await navigator.serial.requestPort({filters:[{usbVendorId:0x303a}]});
    status.textContent='Checking the connected chip…';
    transport=new Transport(port);
    const loader=new ESPLoader({transport,baudrate:115200});
    await program(loader,image,(i,written,total)=>{
      bar.hidden=false;
      bar.value=Math.round(100*(i===0?written:0x9000+written)/(image.length-0x5000));
      status.textContent=written===total?'Verifying data…':'Installing · '+bar.value+'% · Keep USB connected.';
    });
    installed=true;
    await loader.after('hard_reset');
  }catch(e){
    if(e.name==='NotFoundError')status.textContent='No port selected. Choose Install to try again.';
    else if(!installed){
      status.textContent=e.message.startsWith('This installer')?e.message:'Installation failed. '+e.message;
      get('help').open=true;
    }
  }finally{
    if(transport)await transport.disconnect().catch(()=>{});
    bar.hidden=true;
    button.disabled=false;
    if(installed){
      status.textContent='Installed. Wait for the display to start. If it stays blank, reconnect the cable.';
      button.hidden=get('warning').hidden=true;
      get('next').hidden=false;
      get('next').focus();
    }
  }
};
prepare();
