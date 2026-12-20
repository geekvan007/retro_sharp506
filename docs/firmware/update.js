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
  label('status',loader?'Loader':s?'Connected':target?'Waiting':'Offline');
  $('status').className=s?'on':'';
  label('board',s?(s.valid?'Retro 506  ·  v'+api.version(s.version)+'  ·  '+api.hex(s.crc):'Recovery mode'):
    uid?'Original board selected':'Select Retro 506 in the browser.');
  label('mode',loader || expected || complete?'Loader connected':
    'Allow Retro 506 Loader when prompted.');
  label('result',complete?'Device, version, size and CRC32 match.':
    confirmed?'Flash verified. Waiting for the application.':
    expected?'Waiting to read the application version.':
    'Keep the board connected and leave this tab open.');
  const caption=writing?'Writing…':waiting?'Waiting for USB…':
    complete?'Finish and disconnect':!s?
    (target?'Connect '+names[target-1]:'Connect device'):
    loader?'Write firmware':'Enter update mode';
  label('action',caption);
  $('action').disabled=busy || !supported || !pkg;
  $('close').hidden=!uid || complete || busy;
  $('run').hidden=busy || !loader || !s.valid || s.updating;
  Releases.lock(busy || !!expected || complete);
  for(const id of ['reset','choose','file']) $(id).disabled=busy || !!expected || complete;
}
async function task(fn) {
  if (busy) return;
  busy=true;
  render();
  try {await fn();}
  catch(e){say(e.name==='NotAllowedError'?'Grant device access in the browser.':e.message,true);}
  finally {busy=false; render();}
}
async function choose(file,item) {
  pkg=null;
  $('reset').hidden=!!item;
  if(!item) Releases.local();
  say(item?'Checking v'+item.version+'…':'Checking local package…');
  meter(null);
  display(null);
  for (const id of ['size','crc','fileName']) label(id,'—');
  label('source',item?item.label.toUpperCase():'LOCAL FILE');
  if(item) file=await Releases.load(item);
  if(file.size>api.limit+28) throw Error('File too large.');
  const candidate=api.parse(new Uint8Array(await file.arrayBuffer()));
  if(candidate.overlapsROM) throw Error('Package would overwrite the calculator ROM.');
  if(candidate.overlapsSettings) throw Error('Package would overwrite saved settings. Use Device controls to review this file.');
  if(candidate.overlapsState) throw Error('Package would overwrite calculator saves. Use Device controls to review this file.');
  pkg=candidate;
  display(api.version(pkg.version));
  label('size',pkg.size.toLocaleString('en-US')+' B');
  label('crc',api.hex(pkg.crc));
  label('fileName',file.name);
  if (!supported) say('Use desktop Chrome or Edge over HTTPS.',true);
  else say(!item?'Use only a trusted local file.':'Package verified. Calculator saves, settings and ROM will be preserved.');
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
    throw Error('Select the correct Retro 506 device.');
  const conn=link(device);
  try {
    await device.open();
    const state=conn.state=await api.info(conn.exchange);
    if (state.loader!==(device.productId===2) || state.reboot || (uid && state.uid!==uid))
      throw Error('Reconnect the same board.');
    uid=state.uid;
    if(expected){
      api.verify(expected,state);
      complete=true;
      meter(100);
      say('Update verified. Running '+ 'v'+api.version(state.version));
    } else if(state.loader) {
      say(state.valid?'Check the version before writing.':
        'The app is invalid. Write a complete package.',!state.valid);
    } else {
      const same=state.valid && pkg && state.version===pkg.version && state.size===pkg.size && state.crc===pkg.crc;
      say(same?'This version is already installed.':
        'Exit settings and keep S1 in clock mode.');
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
  say(pid===2?'Looking for the loader…':
    'Waiting up to 45 seconds for the app.');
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
    say(pid===2?'Click below to authorize Retro 506 Loader.':
      'USB did not reconnect. Keep the battery connected, unplug USB for 10 seconds, then reconnect and check the version.',true);
  } finally {waiting=false;}
}
async function write(){
  const {exchange,state}=session;
  const targetVersion='v'+api.version(pkg.version);
  if(!confirm('Write '+targetVersion+' to this board? Keep USB and power connected.')) return;
  writing=true;
  meter(0);
  render();
  say('Writing. Keep USB connected.');
  let committing=false;
  try {
    expected=await api.install(async tx=>{
      if(tx[1]===4) committing=true;
      return exchange(tx);
    },pkg,state,(pos,total)=>{
      meter(Math.floor(99*pos/total));
      if(pos===total) say('Verifying flash…');
    });
    confirmed=true;
  } catch(e) {
    if(committing){
      expected={uid,version:pkg.version,crc:pkg.crc,size:pkg.size};
      target=1;
      await closeDevice();
      say('The loader did not confirm the write. Reconnect to check the app version. If only the loader appears, click Disconnect and select it again.',true);
    } else {
      await closeDevice();
      target=2;
      say('Write interrupted. Reconnect the loader and install a complete package.'+' '+e.message,true);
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
    if(devices.length!==1) throw Error('Select one Retro 506.');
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
$('reset').onclick=()=>task(()=>choose(null,Releases.selected()));
$('close').onclick=()=>task(reset);
$('run').onclick=()=>task(async()=>{
  await api.run(session.exchange);
  await reconnect(1);
});
if (supported) navigator.hid.addEventListener('disconnect',event=>{
  if(session?.device!==event.device) return;
  session.disconnect();
  session=null;
  if(!busy && !complete) say('USB disconnected. Reconnect the same board.',true);
  render();
});
window.addEventListener('beforeunload',event=>{
  if(writing){event.preventDefault(); event.returnValue=true;}
});
Releases.init(item=>task(()=>choose(null,item)));
