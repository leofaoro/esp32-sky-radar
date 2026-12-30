// ESP32-C6 huge_app layout. Leave NVS (0x9000–0xdfff) and the filesystem untouched.
export function parts(image) {
  const view=new DataView(image.buffer,image.byteOffset,image.byteLength);
  const word=offset=>view.getUint32(offset,true);
  if(image.length<=0x10000 || image.length>0x310000 ||
     [0,0x10000].some(i=>image[i]!==0xe9 || view.getUint16(i+12,true)!==13) ||
     image[0x8000]!==0xaa || image[0x8001]!==0x50 ||
     word(0x8004)!==0x9000 || word(0x8008)!==0x5000 ||
     word(0x8024)!==0xe000 || word(0x8044)!==0x10000 || word(0x8048)!==0x300000)
    throw Error('Unexpected firmware layout. Reload the installer before trying again.');
  return [{address:0,data:image.slice(0,0x9000)},{address:0xe000,data:image.slice(0xe000)}];
}

export async function program(loader, image, reportProgress) {
  const fileArray=parts(image);
  await loader.main();
  if(loader.chip.CHIP_NAME!=='ESP32-C6')
    throw Error('This installer requires an ESP32-C6. No firmware was written.');
  await loader.writeFlash({fileArray, flashSize:'keep', flashMode:'keep', flashFreq:'keep',
    eraseAll:false, compress:true, reportProgress});
}
