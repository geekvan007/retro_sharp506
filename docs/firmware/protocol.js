/* Shared by the WebHID UI and hardware transport tests. No report IDs. */
'use strict';
const Retro506 = (() => {
  const base = 0x08000c00, limit = 0x08010000 - base, magic = 'R506HID2';
  const decoder = new TextDecoder();
  const word = (b,i) => new DataView(b.buffer,b.byteOffset,b.byteLength).getUint32(i,true);
  const version = n => [16,8,0].map(s => (n >>> s) & 255).join('.');
  const hex = n => n.toString(16).toUpperCase().padStart(8,'0');
  const errors = ['','Invalid packet format','Connect the loader first','Data arrived out of order','Flash write or readback failed',
                  'Firmware verification failed','Check the battery and USB power','Device restarting'];
  function check(test, message) { if (!test) throw Error(message); }
  function crc32(bytes, seed=0) {
    let crc = ~seed;
    for (const b of bytes) {
      crc ^= b;
      for (let j=0; j<8; j++) crc = (crc >>> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
    }
    return ~crc >>> 0;
  }
  function parse(bytes) {
    check(bytes.length>=28 && decoder.decode(bytes.subarray(0,8))===magic,
          'Select a Retro 506 .r506 package');
    const header=bytes.slice(0,28), body=bytes.slice(28);
    const size=word(header,12), v=word(header,16), crc=word(header,20);
    check(crc32(header.subarray(0,24))===word(header,24),'Package header checksum failed');
    check(word(header,8)===base && size===body.length && size>=68 && size<=limit &&
          !(size%4) && v<=0xffffff,'Package size or start address does not match');
    const sp=word(body,0), pc=word(body,4);
    check(sp>0x20000000 && sp<=0x20005000 && !(sp%8) && (pc&1) &&
          pc>=base+64 && pc<base+size,'Invalid application vectors');
    check(word(body,28)===size && word(body,32)===v && word(body,36)===crc &&
          word(body,40)===0x36303552 &&
          crc32(body.subarray(44),crc32(body.subarray(0,36)))===crc,'Application CRC32 mismatch');
    return {header,body,version:v,size,crc,overlapsState:size>limit-8192,overlapsSettings:size>limit-6144,overlapsROM:size>limit-4096};
  }
  async function request(exchange, op, offset=0, payload=new Uint8Array()) {
    const tx = new Uint8Array(64);
    tx.set([0xa5,op,payload.length,0]);
    new DataView(tx.buffer).setUint32(4,offset,true);
    tx.set(payload,8);
    const rx=await exchange(tx);
    check(rx.length===64 && rx[0]===0x5a && rx[1]===op && rx[3]<=1 &&
          decoder.decode(rx.subarray(32,40))===magic && word(rx,24)===base &&
          word(rx,28)===limit,'Device or protocol version mismatch');
    check(!rx[2],errors[rx[2]] || 'Device rejected the request');
    const flags=word(rx,20);
    return {loader:!!rx[3], offset:word(rx,4), version:word(rx,8), crc:word(rx,12),
            size:word(rx,16), valid:!!(flags&1), updating:!!(flags&2), reboot:!!(flags&4),
            rom:!!(flags&8), uid:[40,44,48].map(i=>hex(word(rx,i))).join('')};
  }
  const info = exchange => request(exchange,1);
  async function enter(exchange) {
    const s=await request(exchange,6,0,new TextEncoder().encode(magic));
    check(s.reboot && !s.loader,'Could not enter update mode');
  }
  async function run(exchange) {
    const s=await request(exchange,7);
    check(s.reboot && s.valid,'No bootable application');
  }
  async function install(exchange, pkg, previous, progress=()=>{}, cancelled=()=>false) {
    const before=await info(exchange);
    check(before.loader && !before.reboot && before.uid===previous.uid,
          'Connect the loader on the same device');
    const {body,header,version,size,crc}=pkg;
    const stop=()=>check(!cancelled(),'Write stopped. Restart the update');
    stop();
    const start=await request(exchange,2,0,header);
    check(start.loader && !start.reboot && start.uid===before.uid && start.updating && start.offset===0,'Device is not ready');
    let offset=0;
    try {
      while (offset<size) {
        stop();
        const count=Math.min(56,size-offset,1024-offset%1024);
        const ack=await request(exchange,3,offset,body.subarray(offset,offset+count));
        offset+=count;
        check(ack.loader && ack.updating && !ack.valid && ack.offset===offset &&
              ack.uid===before.uid,'Unexpected write offset');
        progress(offset,size);
      }
      stop();
    } catch (e) {
      try { await request(exchange,5); } catch {}
      throw e;
    }
    const end=await request(exchange,4,size);
    check(end.loader && end.reboot && end.valid && end.crc===crc && end.size===size &&
          end.version===version && end.uid===before.uid,'Update unconfirmed. Reconnect the device');
    return {uid:before.uid,version,crc,size};
  }
  function verify(expected,actual) {
    check(actual.uid===expected.uid && !actual.loader && actual.valid &&
          actual.version===expected.version && actual.crc===expected.crc &&
          actual.size===expected.size,'Device or firmware mismatch after restart');
  }
  const ramBase=0x20001000, ramLimit=14*1024;
  function parseRam(raw) {
    check(raw.length>=68 && raw.length<=ramLimit,'Choose a RAM binary of 68 bytes to 14 KiB.');
    const pc=word(raw,4);
    check(word(raw,0)===0x20005000 && (pc&1) && pc>=ramBase+64 && pc<ramBase+raw.length,
          'Invalid RAM vectors. Link with ram.ld at 0x20001000.');
    const body=new Uint8Array((raw.length+3)&~3);
    body.set(raw);
    return {body,crc:crc32(body)};
  }
  async function runRam(exchange,raw,previous,progress=()=>{}) {
    const {body,crc}=parseRam(raw);
    const before=await info(exchange);
    check(!before.loader && before.valid && !before.reboot && before.version>=0x01020f &&
          before.uid===previous.uid,'Connect the same board running v1.2.15 or later.');
    const header=new Uint8Array(20), view=new DataView(header.buffer);
    header.set(new TextEncoder().encode('R506RAM1'));
    view.setUint32(8,ramBase,true);
    view.setUint32(12,body.length,true);
    view.setUint32(16,crc,true);
    const ack=(s,n,last=false)=>check(s.uid===before.uid && !s.loader && s.valid &&
      s.offset===n && s.reboot===last && s.updating!==last,'Unexpected RAM transfer reply.');
    ack(await request(exchange,16,0,header),0);
    try {
      for (let i=0;i<body.length;i+=56) {
        const part=body.subarray(i,i+56);
        ack(await request(exchange,17,i,part),i+part.length);
        progress(i+part.length,body.length);
      }
    } catch (e) {
      try { await request(exchange,19); } catch {}
      throw e;
    }
    ack(await request(exchange,18,body.length,header.subarray(16)),body.length,true);
    return crc;
  }
  return {ramLimit,parseRam,runRam,info,parse,enter,run,install,verify,hex,version,limit};
})();
if (typeof module !== 'undefined') module.exports=Retro506;
