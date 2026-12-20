'use strict';
// Keep the packet format and HID exchange shared with the desktop controls.
const $ = id => document.getElementById(id);
const api = Retro506;
const names = ['Retro 506','Retro 506 Loader'];
const filters = [1,2].map(productId => ({vendorId:0x1209,productId,usagePage:0xff00,usage:1}));
const supported = !!navigator.hid && window.isSecureContext;
const sleep = ms => new Promise(resolve=>setTimeout(resolve,ms));

// Bind the input listener before queuing OUT. One report is in flight at a time.
function link(device) {
  let rejectPending;
  function exchange(tx) {
    return new Promise((resolve,reject)=>{
      if (rejectPending || !device.opened) return reject(Error('Device busy or disconnected.'));
      const timer=setTimeout(()=>finish(Error('Device timed out. Reconnect and try again.')),3500);
      function finish(error,result) {
        clearTimeout(timer);
        device.removeEventListener('inputreport',receive);
        rejectPending=null;
        if (error) reject(error);
        else resolve(result);
      }
      function receive(e) {
        if (e.reportId===0 && e.data.byteLength===64)
          finish(null,new Uint8Array(e.data.buffer,e.data.byteOffset,64).slice());
      }
      rejectPending=finish;
      device.addEventListener('inputreport',receive);
      device.sendReport(0,tx).catch(finish);
    });
  }
  return {device,exchange,disconnect(){ rejectPending?.(Error('USB disconnected. Reconnect the device.')); }};
}

function matches(d) {
  return d.vendorId===0x1209 && [1,2].includes(d.productId) && d.productName===names[d.productId-1] &&
      d.collections.some(c=>c.usagePage===0xff00 && c.usage===1);
}

const hash='78a3ddf88fcf43a1a7d9a19d668a9001e6dea7f6a5c41abf1a7859363085739f';
const lang=new URLSearchParams(location.search).get('lang');
const en=lang ? lang==='en' : !navigator.language.toLowerCase().startsWith('zh');
const t=(zh,english)=>en?english:zh;
if (en) {
  document.documentElement.lang='en';
  for (const node of document.querySelectorAll('[data-en]')) node.textContent=node.dataset.en;
  $('lang').textContent='简体中文';
}
$('lang').onclick=()=>{ location.search=en?'?lang=zh':'?lang=en'; };
const label=(id,s)=>{ $(id).textContent=s; };
let session, pkg, uid, target=0, expected, confirmed=false, complete=false;
let busy=false, writing=false, waiting=false;
function say(msg='',warn=false) {
  label('notice',msg);
  $('notice').classList.toggle('warn',warn);
}
function meter(n) {
  $('bar').hidden=n===null;
  document.querySelector('progress').value=n || 0;
  document.querySelector('output').textContent=(n || 0)+'%';
}
function display(v) {
  label('version',v?'v'+v:'—');
  const svg=$('digits'), ns=svg.namespaceURI;
  svg.replaceChildren();
  const parts=['5,3 8,0 24,0 27,3 24,6 8,6','28,4 31,7 31,24 28,27 25,24 25,7',
    '28,30 31,33 31,50 28,53 25,50 25,33','5,54 8,51 24,51 27,54 24,57 8,57',
    '4,30 7,33 7,50 4,53 1,50 1,33','4,4 7,7 7,24 4,27 1,24 1,7','5,28 8,25 24,25 27,28 24,31 8,31'];
  const chars=(v||'---').match(/.\.?/g);
  const count=Math.max(7,chars.length);
  svg.setAttribute('viewBox','0 0 '+count*44+' 62');
  for(let i=0;i<count;i++) {
    const char=chars[i+chars.length-count]||' ';
    const bits=char[0]==='-'?64:([63,6,91,79,102,109,125,7,127,111][char[0]]||0);
    const g=document.createElementNS(ns,'g');
    g.setAttribute('transform','translate('+(i*44+6)+' 2) skewX(-5)');
    parts.forEach((p,j)=>{
      const segment=document.createElementNS(ns,'polygon');
      segment.setAttribute('points',p);
      segment.setAttribute('opacity',bits&(1<<j)?1:0.075);
      g.append(segment);
    });
    if(char.endsWith('.')) {
      const point=document.createElementNS(ns,'circle');
      point.setAttribute('cx',38); point.setAttribute('cy',54); point.setAttribute('r',3.6);
      g.append(point);
    }
    svg.append(g);
  }
}
function render(){
  const s=session?.state, loader=s?.loader;
  const step=complete ? 4 : writing || expected || loader ? 3 : target===2 || s ? 2 : 1;
  document.querySelectorAll('li').forEach((li,i)=>{
    const done=i+1<step;
    li.className=done?'done':i+1===step?'active':'';
    li.firstElementChild.textContent=done?'✓':String(i+1);
  });
  label('status',loader?'Loader':s?t('已连接','Connected'):target?t('等待连接','Waiting'):t('未连接','Offline'));
  $('status').className=s?'on':'';
  label('board',s?(s.valid?'Retro 506  ·  v'+api.version(s.version)+'  ·  '+api.hex(s.crc):t('恢复模式','Recovery mode')):
    uid?t('已锁定原设备','Original device selected'):t('在浏览器中选择 Retro 506。','Select Retro 506 in the browser.'));
  label('mode',loader || expected || complete?t('已进入加载器','Loader connected'):
    t('首次进入时，请授权 Retro 506 Loader。','Allow Retro 506 Loader when prompted.'));
  label('result',complete?t('设备、版本、长度和 CRC32 均匹配。','Device, version, size and CRC32 match.'):
    confirmed?t('写入已校验，等待应用重连。','Flash verified. Waiting for the application.'):
    expected?t('等待重新读取应用版本。','Waiting to read the application version.'):
    t('写入期间请勿断电、拔线或关闭页面。','Keep power, USB and this tab connected while writing.'));
  const caption=writing?t('正在写入…','Writing…'):waiting?t('正在等待 USB…','Waiting for USB…'):
    complete?t('完成并断开','Finish and disconnect'):!s?
    (target?t('连接 ','Connect ')+names[target-1]:t('连接设备','Connect device')):
    loader?t('写入固件','Write firmware'):t('进入升级模式','Enter update mode');
  label('action',caption);
  $('action').disabled=busy || !supported || (!pkg && !complete);
  $('close').hidden=!uid || complete || busy;
  $('run').hidden=busy || !loader || !s.valid || s.updating;
  for(const id of ['reset','choose','file']) $(id).disabled=busy || !!expected || complete;
  $('lang').disabled=busy || !!uid;
}
async function task(fn) {
  if (busy) return;
  busy=true;
  render();
  try {await fn();}
  catch(e){say(e.name==='NotAllowedError'?t('请在弹窗中授权设备。','Grant device access in the browser.'):e.message,true);}
  finally {busy=false; render();}
}
async function choose(file) {
  pkg=null;
  $('reset').hidden=!file;
  meter(null);
  display(null);
  for (const id of ['size','crc','fileName']) label(id,'—');
  label('source',file?t('本地文件','Local file'):t('发布版本','Release'));
  const name='retro506-v1.2.9.r506';
  if (!file) {
    const res=await fetch(name,{cache:'no-store'});
    if (!res.ok) throw Error(t('无法下载，请选择本地升级包。','Download failed. Choose a local package.'));
    file=await res.blob();
    const digest=new Uint8Array(await crypto.subtle.digest('SHA-256',await file.arrayBuffer()));
    if (Array.from(digest,b=>b.toString(16).padStart(2,'0')).join('')!==hash)
      throw Error(t('发布包 SHA-256 不匹配。','Release SHA-256 mismatch.'));
  }
  if(file.size>api.limit+28) throw Error(t('文件过大。','File too large.'));
  const candidate=api.parse(new Uint8Array(await file.arrayBuffer()));
  if(candidate.overlapsROM) throw Error(t('文件会覆盖计算器 ROM，已拒绝。','Package would overwrite the calculator ROM.'));
  pkg=candidate;
  display(api.version(pkg.version));
  label('size',pkg.size.toLocaleString('en-US')+' B');
  label('crc',api.hex(pkg.crc));
  label('fileName',file.name || name);
  if (!supported) say(t('请用桌面 Chrome 或 Edge 通过 HTTPS 打开此页。','Use desktop Chrome or Edge over HTTPS.'),true);
  else say(file.name?t('请确认本地文件来源可信。','Use only a trusted local file.'):t('发布包校验通过，保留计算器 ROM。','Release verified. Calculator ROM is preserved.'));
}
async function closeDevice(){
  const old=session;
  session=null;
  old?.disconnect();
  if(old?.device.opened) await old.device.close().catch(()=>{});
}
async function reset(){
  await closeDevice();
  target=0; expected=uid=null; complete=confirmed=false;
  meter(null); say();
}
async function open(device) {
  if(!device || !matches(device) || (target && device.productId!==target))
    throw Error(t('请选择对应的 Retro 506 设备。','Select the correct Retro 506 device.'));
  const conn=link(device);
  try {
    await device.open();
    const state=conn.state=await api.info(conn.exchange);
    if (state.loader!==(device.productId===2) || state.reboot || (uid && state.uid!==uid))
      throw Error(t('请重新连接同一块板。','Reconnect the same board.'));
    uid=state.uid;
    if(expected){
      api.verify(expected,state);
      complete=true;
      meter(100);
      say(t('升级成功，已确认运行版本 ','Update verified. Running ')+ 'v'+api.version(state.version));
    } else if(state.loader) {
      say(state.valid?t('确认版本后点击写入。','Check the version before writing.'):
        t('应用无效，请写入完整升级包。','The app is invalid. Write a complete package.'),!state.valid);
    } else {
      const same=state.valid && pkg && state.version===pkg.version && state.size===pkg.size && state.crc===pkg.crc;
      say(same?t('已是所选版本，无需重复写入。','This version is already installed.'):
        t('请退出设置菜单，并保持 S1 在时钟档。','Exit settings and keep S1 in clock mode.'));
    }
    session=conn; target=0;
  } catch(e) {
    if(device.opened) await device.close().catch(()=>{});
    throw e;
  }
}
async function reconnect(pid) {
  target=pid;
  await closeDevice();
  waiting=true;
  render();
  say(pid===2?t('正在寻找加载器…','Looking for the loader…'):
    t('等待应用重启，最多 45 秒。','Waiting up to 45 seconds for the app.'));
  try {
    const end=Date.now()+(pid===2?5500:45000);
    while(Date.now()<end){
      await sleep(500);
      const found=(await navigator.hid.getDevices()).filter(d=>matches(d) && d.productId===pid);
      if(found.length!==1) continue;
      try {await open(found[0]); return;}
      catch(e) {
        if(!['NetworkError','InvalidStateError','NotFoundError'].includes(e.name)) throw e;
      }
    }
    say(pid===2?t('点击下方按钮，授权 Retro 506 Loader。','Click below to authorize Retro 506 Loader.'):
      t('未自动重连。请保留电池，拔下 USB 等 10 秒再插回，连接原设备核对版本。','No automatic reconnect. Keep battery power, unplug USB for 10 seconds, then reconnect and check the version.'),true);
  } finally {waiting=false;}
}
async function write(){
  const {exchange,state}=session;
  const targetVersion='v'+api.version(pkg.version);
  if(!confirm(t('确认将 '+targetVersion+' 写入本板？请保持供电和 USB 连接。',
    'Write '+targetVersion+' to this board? Keep USB and power connected.'))) return;
  writing=true;
  meter(0);
  render();
  say(t('正在写入，请勿拔线。','Writing. Keep USB connected.'));
  let committing=false;
  try {
    expected=await api.install(async tx=>{
      if(tx[1]===4) committing=true;
      return exchange(tx);
    },pkg,state,(pos,total)=>{
      meter(Math.floor(99*pos/total));
      if(pos===total) say(t('正在校验 Flash…','Verifying flash…'));
    });
    confirmed=true;
  } catch(e) {
    if(committing){
      expected={uid,version:pkg.version,crc:pkg.crc,size:pkg.size};
      target=1;
      await closeDevice();
      say(t('未收到有效的最终确认。先重连应用核对版本。如仅出现 Loader，请断开会话后重新选择加载器。','No valid commit acknowledgement. Reconnect to verify the app. If only the loader is present, disconnect this session and select the loader.'),true);
    } else {
      await closeDevice();
      target=2;
      say(t('写入未完成。请重新连接加载器，写入完整包。','Write interrupted. Reconnect the loader and install a complete package.')+' '+e.message,true);
    }
    return;
  } finally {writing=false;}
  await reconnect(1);
}
$('action').onclick=()=>task(async()=>{
  if(complete) return reset();
  if(!session){
    const list=await navigator.hid.requestDevice({filters:filters.filter(f=>!target || f.productId===target)});
    const devices=list.filter(matches);
    if(devices.length!==1) throw Error(t('请只选择一块 Retro 506。','Select one Retro 506.'));
    return open(devices[0]);
  }
  if(session.state.loader) return write();
  await api.enter(session.exchange);
  return reconnect(2);
});
$('choose').onclick=()=>$('file').click();
$('file').onchange=()=>{
  const f=$('file').files[0];
  $('file').value='';
  if(f) task(()=>choose(f));
};
$('reset').onclick=()=>task(()=>choose());
$('close').onclick=()=>task(reset);
$('run').onclick=()=>task(async()=>{
  await api.run(session.exchange);
  await reconnect(1);
});
if (supported) navigator.hid.addEventListener('disconnect',event=>{
  if(session?.device!==event.device) return;
  session.disconnect();
  session=null;
  if(!busy && !complete) say(t('USB 已断开，请重连原设备。','USB disconnected. Reconnect the same board.'),true);
  render();
});
window.addEventListener('beforeunload',event=>{
  if(writing){event.preventDefault(); event.returnValue=true;}
});
task(()=>choose());
