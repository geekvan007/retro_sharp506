/* Shared by the WebHID UI and hardware transport tests. No report IDs. */
'use strict';
const Retro506 = (() => {
  const base = 0x08000c00, limit = 0x08010000 - base, magic = 'R506HID2';
  const decoder = new TextDecoder();
  const word = (b,i) => new DataView(b.buffer,b.byteOffset,b.byteLength).getUint32(i,true);
  const version = n => [16,8,0].map(s => (n >>> s) & 255).join('.');
  const hex = n => n.toString(16).toUpperCase().padStart(8,'0');
  const errors = ['','报文格式错误','请先连接升级模式','数据顺序错误','Flash 写入或回读失败',
                  '固件校验失败','请检查电池和 USB 供电','设备即将重启'];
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
          '请选择 Retro 506 的 .r506 升级包');
    const header=bytes.slice(0,28), body=bytes.slice(28);
    const size=word(header,12), v=word(header,16), crc=word(header,20);
    check(crc32(header.subarray(0,24))===word(header,24),'文件头校验失败');
    check(word(header,8)===base && size===body.length && size>=68 && size<=limit &&
          !(size%4) && v<=0xffffff,'升级包大小或起始地址不匹配');
    const sp=word(body,0), pc=word(body,4);
    check(sp>0x20000000 && sp<=0x20005000 && !(sp%8) && (pc&1) &&
          pc>=base+64 && pc<base+size,'应用向量无效');
    check(word(body,28)===size && word(body,32)===v && word(body,36)===crc &&
          word(body,40)===0x36303552 &&
          crc32(body.subarray(44),crc32(body.subarray(0,36)))===crc,'应用 CRC32 校验失败');
    return {header,body,version:v,size,crc,overlapsROM:size>limit-4096};
  }
  async function request(exchange, op, offset=0, payload=new Uint8Array()) {
    const tx = new Uint8Array(64);
    tx.set([0xa5,op,payload.length,0]);
    new DataView(tx.buffer).setUint32(4,offset,true);
    tx.set(payload,8);
    const rx=await exchange(tx);
    check(rx.length===64 && rx[0]===0x5a && rx[1]===op && rx[3]<=1 &&
          decoder.decode(rx.subarray(32,40))===magic && word(rx,24)===base &&
          word(rx,28)===limit,'设备或协议版本不匹配');
    check(!rx[2],errors[rx[2]] || '设备拒绝了请求');
    const flags=word(rx,20);
    return {loader:!!rx[3], offset:word(rx,4), version:word(rx,8), crc:word(rx,12),
            size:word(rx,16), valid:!!(flags&1), updating:!!(flags&2), reboot:!!(flags&4),
            rom:!!(flags&8), uid:[40,44,48].map(i=>hex(word(rx,i))).join('')};
  }
  const info = exchange => request(exchange,1);
  async function enter(exchange) {
    const s=await request(exchange,6,0,new TextEncoder().encode(magic));
    check(s.reboot && !s.loader,'未进入升级模式');
  }
  async function run(exchange) {
    const s=await request(exchange,7);
    check(s.reboot && s.valid,'没有可启动的应用');
  }
  async function install(exchange, pkg, previous, progress=()=>{}, cancelled=()=>false) {
    const before=await info(exchange);
    check(before.loader && !before.reboot && before.uid===previous.uid,
          '请连接同一台设备的升级接口');
    const {body,header,version,size,crc}=pkg;
    const stop=()=>check(!cancelled(),'已停止写入，请重新升级');
    stop();
    const start=await request(exchange,2,0,header);
    check(start.updating && start.offset===0,'设备未准备好');
    let offset=0;
    try {
      while (offset<size) {
        stop();
        const count=Math.min(56,size-offset,1024-offset%1024);
        const ack=await request(exchange,3,offset,body.subarray(offset,offset+count));
        offset+=count;
        check(ack.loader && ack.updating && !ack.valid && ack.offset===offset &&
              ack.uid===before.uid,'写入进度不一致');
        progress(offset,size);
      }
      stop();
    } catch (e) {
      try { await request(exchange,5); } catch {}
      throw e;
    }
    const end=await request(exchange,4,size);
    check(end.loader && end.reboot && end.valid && end.crc===crc && end.size===size &&
          end.version===version && end.uid===before.uid,'设备未确认升级，请重新连接');
    return {uid:before.uid,version,crc,size};
  }
  function verify(expected,actual) {
    check(actual.uid===expected.uid && !actual.loader && actual.valid &&
          actual.version===expected.version && actual.crc===expected.crc &&
          actual.size===expected.size,'重启后的设备或固件不匹配');
  }
  return {info,parse,enter,run,install,verify,hex,version,limit};
})();
if (typeof module !== 'undefined') module.exports=Retro506;
