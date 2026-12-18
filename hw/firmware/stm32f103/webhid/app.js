'use strict';

const $ = id => document.getElementById(id);
const api = Retro506;
const names = ['Retro 506','Retro 506 Loader'];
const filters = [1,2].map(productId => ({vendorId:0x1209,productId,usagePage:0xff00,usage:1}));
const supported = !!navigator.hid && window.isSecureContext;
const sleep = ms => new Promise(resolve=>setTimeout(resolve,ms));
let session, pkg, expected, waiting, busy=false, writing=false, cancelled=false, keypad=false;

let polling=null, changeLevel=false, changeZone=false, changeTime=false;
const pad=n=>String(n).padStart(2,'0');
const hourCode=h=>(h<0?'-':'+')+pad(Math.abs(h));
const zoneText=h=>'UTC'+hourCode(h)+':00';
const clockText=(h,m,s)=>[h,m,s].map(pad).join(':');
// HID commands and the native time field require colons. Only format display text.
const displayTime=value=>value.replaceAll(':','-');
function pcClock() {
  const now=new Date(), offset=-now.getTimezoneOffset();
  const time=clockText(now.getHours(),now.getMinutes(),now.getSeconds());
  const label='UTC'+(offset<0?'-':'+')+pad(Math.floor(Math.abs(offset)/60))+':'+pad(Math.abs(offset)%60);
  $('pcTime').textContent=displayTime(time)+' · '+label;
  return {now,offset,time};
}
for (let h=-12;h<=14;h++) $('zone').add(new Option(zoneText(h),hourCode(h)));
$('zone').value='+00';
pcClock();
setInterval(pcClock,1000);

function note(text,kind='') {
  $('feedback').textContent=text;
  $('feedback').className=kind;
}
function panel(upgrade) {
  $('preferences').hidden=upgrade;
  $('updater').hidden=$('upgradeNote').hidden=!upgrade;
  $('showSettings').setAttribute('aria-pressed',String(!upgrade));
  $('showUpdate').setAttribute('aria-pressed',String(upgrade));
}
$('showSettings').onclick=()=>panel(false);
$('showUpdate').onclick=()=>panel(true);
function preferenceControls(app) {
  const locked=!app || busy || session.menu;
  $('showSettings').disabled=writing || !!session?.state?.loader || !!waiting;
  $('showUpdate').disabled=writing;
  $('brightness').disabled=!!locked;
  $('zone').disabled=$('saveZone').disabled=$('sync').disabled=locked || !session.rtc || !session.modern;
  $('saveTime').disabled=$('manualTime').disabled=locked || !session.rtc;
  $('menuWarning').hidden=!session?.menu;
  if (!app) {
    $('currentTime').textContent='HH-MM-SS';
    $('currentZone').textContent='UTC —';
    $('level').textContent='—';
    $('zone').value='+00';
    $('manualTime').value='';
    $('brightness').value='75';
    changeLevel=changeZone=changeTime=false;
  }
}
async function sendText(text) {
  const tx=new Uint8Array(64);
  tx.set(new TextEncoder().encode(text));
  const reply=await session.exchange(tx);
  return new TextDecoder().decode(reply).replace(/[\r\n\0]+$/,'');
}
async function readPreferences(r,force) {
  const c=session, wasInMenu=c.menu, hadRtc=c.rtc;
  c.menu=!!(r[1]&64);
  c.rtc=!!(r[1]&4);
  if (c.modern && (force || c.zone===undefined || (wasInMenu && !c.menu) || Date.now()-c.zoneRead>5000)) {
    const offset=await sendText('TZ');
    if (!/^[+-]\d{2}$/.test(offset) || +offset<-12 || +offset>14) throw Error('设备返回的时区无效');
    c.zone=Number(offset);
    c.zoneRead=Date.now();
  }
  if (session!==c) return;
  const current=clockText(r[6],r[7],r[8]);
  $('currentTime').textContent=c.rtc?displayTime(current):'HH-MM-SS';
  $('currentZone').textContent=c.modern?zoneText(c.zone):'旧版固件';
  c.brightness=r[4];
  if (!changeLevel) {
    $('brightness').value=c.brightness;
    $('level').textContent=r[4]+'%';
  }
  if (!changeZone && c.modern) $('zone').value=hourCode(c.zone);
  if (!changeTime && document.activeElement!==$('manualTime') && c.rtc) $('manualTime').value=current;
  $('lightHint').textContent=(r[1]&8)?'低电量保护中，实际亮度上限为 25%。':'每档 5%，松开滑块后保存。';
  if (wasInMenu!==c.menu || hadRtc!==c.rtc) {
    render();
    if (c.menu) note('正在使用本机菜单。按 = 保存或 ON/C 退出。');
    else if (!c.modern) note('升级到 1.2.0 或更高版本后可设置时区和同步电脑。','warn');
    else if (!c.rtc) note('设备时钟未就绪。','warn');
    else note('已读取设备设置。','good');
  }
}
async function syncClock(requested=false) {
  const {now,offset,time}=pcClock();
  const integral=offset%60===0 && offset>=-720 && offset<=840;
  const zone=integral?offset/60:session.zone;
  const local=new Date(now.getTime()+zone*3600000);
  const value=integral?time:clockText(local.getUTCHours(),local.getUTCMinutes(),local.getUTCSeconds());
  changeTime=changeZone=false;
  await command((requested?'PCSYNC ':'SYNC ')+value+' '+hourCode(zone));
  if (session.zone!==zone) throw Error('时区回读不一致，请刷新设备状态');
  note(integral?'已同步电脑时间和时区 · '+zoneText(zone):
    '电脑时区不是整点，已按设备的 '+zoneText(zone)+' 换算并校时。','good');
}
$('brightness').oninput=()=>{
  changeLevel=true;
  $('level').textContent=$('brightness').value+'%';
};
const slider=$('brightness');
slider.onchange=async()=>{
  const focused=document.activeElement===slider;
  const value=slider.value;
  changeLevel=false;
  await task(async()=>{
    await command('BRIGHT '+value);
    if (session.brightness!==Number(value)) throw Error('亮度回读不一致');
    note('已保存亮度 '+value+'%。','good');
  });
  if (focused && document.activeElement===document.body && !slider.disabled)
    slider.focus({preventScroll:true});
};
// Older builds and the serial port can leave a value between two stops.
// Match the physical +/- keys on the first arrow press from such a value.
slider.onkeydown=e=>{
  const level=session?.brightness, step=Number(slider.step);
  if (busy || !level || level%step===0) return;
  const up=e.key==='ArrowUp' || e.key==='ArrowRight';
  if (!up && e.key!=='ArrowDown' && e.key!=='ArrowLeft') return;
  e.preventDefault();
  slider.value=(up?Math.ceil(level/step):Math.floor(level/step))*step;
  slider.dispatchEvent(new Event('input'));
  slider.dispatchEvent(new Event('change'));
};
$('zone').onchange=()=>{changeZone=true;};
$('manualTime').oninput=()=>{changeTime=true;};
$('sync').onclick=()=>task(()=>syncClock());
$('saveZone').onclick=()=>task(async()=>{
  const zone=$('zone').value;
  changeZone=false;
  await command('TZ '+zone);
  if (session.zone!==Number(zone)) throw Error('时区回读不一致');
  note('已设置 '+zoneText(session.zone)+'，设备时间已换算。','good');
});
$('saveTime').onclick=()=>task(async()=>{
  let value=$('manualTime').value;
  if (value.length===5) value+=':00';
  if (!/^\d\d:\d\d:\d\d$/.test(value)) throw Error('请输入有效的时、分、秒。');
  if (changeZone && +$('zone').value!==session.zone) throw Error('请先设置时区，再写入当地时间。');
  changeTime=false;
  await command('TIME '+value);
  note('已设置设备时间 '+displayTime(value)+'。','good');
});

// Serialize background feature reads and the front-panel SYnC request
// with all user actions. Never poll the recovery interface.
async function pollState() {
  if (!session || session.state.loader || waiting || writing || busy || polling) return;
  const conn=session;
  polling=(async()=>{
    try {
      const flags=await snapshot(false);
      if ((flags&0xc0)===0xc0 && !busy && conn===session && conn.modern) await syncClock(true);
    } catch (e) {
      if (session===conn) note(e.message||'读取失败，请重新连接。','warn');
    }
  })();
  await polling;
  polling=null;
}
setInterval(pollState,500);

function tell(title, message, kind='') {
  if (kind==='warn' || (!session && !waiting && !pkg)) note(message,kind);
  $('step').textContent=title;
  $('message').textContent=message;
  $('message').className=kind;
}
function progress(n) {
  $('percent').textContent=n+'%';
  $('progress').value=n;
}
function render() {
  const s=session?.state;
  const app=s && !s.loader;
  preferenceControls(app);
  $('status').textContent=app?'已连接':s?'升级模式':'未连接';
  $('status').className=app?'online':s?'loader':'';
  $('version').textContent=s?.valid?'v'+api.version(s.version):s?'需要恢复':'—';
  $('connect').textContent=session?'断开连接':waiting?'连接 '+names[+waiting.loader]:'连接设备';
  $('connect').disabled=busy || !supported;
  for (const id of ['clock','keypad','refresh','calc']) $(id).disabled=busy || !app;
  $('calc').disabled ||= !s?.rom;
  if (session?.menu) for (const id of ['clock','calc','keypad']) $(id).disabled=true;
  $('drop').disabled=$('local').disabled=$('file').disabled=$('confirm').disabled=busy;
  $('run').hidden=!s?.loader || !s.valid || writing || s.updating;
  $('run').disabled=busy;
  $('cancel').hidden=!writing;
  $('upgrade').textContent=writing?'正在写入…':s?.loader?'写入固件':'进入升级模式';
  $('upgrade').disabled=busy || !s || session.menu || !pkg || (pkg.overlapsROM && !$('confirm').checked);
  if (!app) {
    showKeypadTest(false);
    $('mode').textContent=s?'LOADER':'USB';
    $('rom').textContent=$('voltage').textContent=$('keypad').textContent='—';
    $('keypad').setAttribute('aria-checked','false');
    display();
  }
}
async function task(fn) {
  if (busy) return;
  busy=true;
  render();
  try { if (polling) await polling; await fn(); }
  catch (error) {
    const detail=error.name==='NotAllowedError'?'请在浏览器中选择设备。':error.message;
    tell('操作未完成', detail,'warn');
  } finally { busy=false; render(); }
}

// Bind the input listener before queuing OUT. One report is in flight at a time.
function link(device) {
  let rejectPending;
  function exchange(tx) {
    return new Promise((resolve,reject)=>{
      if (rejectPending || !device.opened) return reject(Error('设备忙或已断开'));
      const timer=setTimeout(()=>finish(Error('设备响应超时，请重新连接')),3500);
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
  return {device,exchange,disconnect(){ rejectPending?.(Error('USB 已断开，请重新连接')); }};
}
async function close() {
  const old=session;
  session=null;
  old?.disconnect();
  if (old?.device.opened) await old.device.close().catch(()=>{});
}
function matches(d) {
  return d.vendorId===0x1209 && [1,2].includes(d.productId) && d.productName===names[d.productId-1] &&
      d.collections.some(c=>c.usagePage===0xff00 && c.usage===1);
}
async function open(device) {
  if (!device || !matches(device)) throw Error('请选择 Retro 506 或 Retro 506 Loader');
  const conn=link(device);
  try {
    await device.open();
    const s=conn.state=await api.info(conn.exchange);
    if (s.loader!==(device.productId===2) || (waiting && waiting.uid!==s.uid))
      throw Error('请连接刚才操作的同一台设备');
    conn.modern=s.version>=0x010200;
    session=conn;
    waiting=null;
    if (s.loader) {
      panel(true);
      expected=null;
      tell(s.valid?'升级模式已就绪':'恢复模式已就绪',
           s.valid?'确认升级包后点「写入固件」。写入后无法回退到原应用。':'应用未通过校验。请选择可信的完整升级包重新写入。',s.valid?'':'warn');
      return;
    }
    if (expected) {
      const wanted=expected;
      expected=null;
      api.verify(wanted,s);
      progress(100);
      tell('升级成功','已重连同一台设备，版本、长度和 CRC32 均已核对。','good');
    } else tell('设备已连接',pkg?'确认版本后进入升级模式。':'选择升级包，或使用本地构建。');
    await snapshot();
  } catch (error) {
    if (session!==conn && device.opened) await device.close().catch(()=>{});
    throw error;
  }
}
async function reconnect(uid,loader) {
  waiting={uid,loader};
  await close();
  render();
  tell('正在等待设备重启','正在查找 '+names[+loader]+'…');
  for (let i=0;i<12;i++) {
    await sleep(450);
    const found=(await navigator.hid.getDevices()).filter(d=>matches(d) && d.productId===(loader?2:1));
    if (found.length===1) {
      try { await open(found[0]); return; }
      catch(e) { if (session) throw e; }
    }
  }
  tell(loader?'请连接升级接口':'写入完成，等待重连核验',
       '点「连接 '+names[+loader]+'」，在浏览器中选择该设备。');
}

function display(bytes) {
  const svg=$('display');
  const masks=bytes ? [0, ...[6,7,8,9,10,11,0,1,2,3,4,5].map(i=>bytes[i])]
                    : [0,0,0,0,0,0x6d,0x3f,0x7d,0,0,0,0,0];
  const lines=['5,2 17,2','19,5 19,17','19,23 19,35','5,38 17,38',
               '3,23 3,35','3,5 3,17','5,20 17,20'];
  const make=(type,attrs,lit)=>{
    const el=document.createElementNS(svg.namespaceURI,type);
    for (const [name,value] of Object.entries(attrs)) el.setAttribute(name,value);
    if (lit) el.classList.add('lit');
    return el;
  };
  svg.replaceChildren();
  masks.forEach((mask,i)=>{
    const g=make('g',{transform:'translate('+(6+26*i)+' 2) skewX(-5)', fill:'#103628'});
    for (const [k,line] of lines.entries()) {
      const [[x,y],[xx,yy]]=line.split(' ').map(s=>s.split(',').map(Number));
      const pts=x===xx?[[x,y-2],[x+2,y],[x+2,yy],[x,yy+2],[x-2,yy],[x-2,y]]:
        [[x-2,y],[x,y-2],[xx,y-2],[xx+2,y],[xx,y+2],[x,y+2]];
      g.append(make('polygon',{points:pts.join(' ')},mask&(1<<k)));
    }
    g.append(make('circle',{cx:24,cy:38,r:2},mask&128));
    svg.append(g);
  });
}
function showKeypadTest(active) {
  const field=$('keypadTest');
  field.parentElement.hidden=!active;
  if (!active) field.value='';
}
async function snapshot(force=true) {
  const conn=session;
  const view=await conn.device.receiveFeatureReport(0);
  let r=new Uint8Array(view.buffer,view.byteOffset,view.byteLength);
  if (r.length===33 && r[0]===0) r=r.subarray(1);
  if (r.length!==32 || r[0]!==1 || session!==conn) throw Error('无法读取设备状态');
  keypad=!!(r[1]&32);
  showKeypadTest(keypad && !(r[1]&64));
  const flags=['LRN','STAT','M','E','GRAD','RAD','DEG'].filter((_,i)=>r[31]&(1<<i));
  $('mode').textContent=(r[1]&64)?'SET':keypad?'PC':(r[1]&1)?'CLOCK':['CALC',...flags].join(' · ');
  $('rom').textContent=r[1]&2?'已载入':'无';
  const mv=r[2]+256*r[3];
  $('voltage').textContent=mv?(mv/1000).toFixed(2)+' V':'采样中';
  $('keypad').setAttribute('aria-checked',String(keypad));
  $('keypad').textContent=keypad?'ON':'OFF';
  display(r.subarray(19));
  await readPreferences(r,force);
  return r[1];
}
async function command(text) {
  if (await sendText(text)!=='OK') throw Error('命令未执行，请检查设备菜单和时钟状态。');
  await sleep(40);
  await snapshot();
}
$('keypad').onclick=()=>task(async()=>{
  await command(keypad?'HID OFF':'HID ON');
  if (keypad) $('keypadTest').focus();
});
$('calc').onclick=()=>task(()=>command('CALC'));
$('clock').onclick=()=>task(()=>command('CLOCK'));
$('refresh').onclick=()=>task(snapshot);
$('connect').onclick=()=>task(async()=>{
  if (session) {
    await close();
    note('连接已关闭，请重新连接设备。');
    tell('连接已关闭','需要继续时，请重新连接设备。');
    return;
  }
  const devices=await navigator.hid.requestDevice({filters});
  if (!devices.length) throw Error('没有选择设备');
  await open(devices.find(matches));
});
if (supported) navigator.hid.addEventListener('disconnect',e=>{
  if (session?.device!==e.device) return;
  session.disconnect();
  session=null;
  if (!busy) tell('设备已断开','重新连接 USB 后，再点「连接设备」。','warn');
  render();
});
else tell('浏览器无法访问 WebHID','请在桌面 Chrome 或 Edge 中打开本地地址 127.0.0.1。','warn');

function selectFile(getFile) {
  task(async()=>{
    pkg=null;
    progress(0);
    $('confirm').checked=false;
    $('overlap').hidden=true;
    $('drop').classList.remove('ready');
    $('filename').textContent='选择或拖入升级包';
    $('meta').textContent='仅在本机读取和校验';
    const file=await getFile();
    if (!file || file.size>api.limit+28) throw Error('请选择大小合适的 .r506 升级包');
    pkg=api.parse(new Uint8Array(await file.arrayBuffer()));
    $('filename').textContent=file.name || 'retro506.r506';
    $('meta').textContent='v'+api.version(pkg.version)+'  ·  '+pkg.size+' B  ·  '+api.hex(pkg.crc);
    $('drop').classList.add('ready');
    $('overlap').hidden=!pkg.overlapsROM;
    if (supported) tell('升级包校验通过',!session?'连接设备后可继续。':session.state.loader?
      '确认版本后点「写入固件」。写入期间请保持供电。':'点击「进入升级模式」，设备将重启为 Retro 506 Loader。','good');
  });
}
$('file').onchange=e=>{
  const file=e.target.files[0];
  e.target.value='';
  if (file) selectFile(()=>file);
};
$('drop').onclick=()=>$('file').click();
document.ondragover=document.ondrop=e=>e.preventDefault();
$('drop').ondragover=()=>$('drop').classList.add('hover');
$('drop').ondragleave=()=>$('drop').classList.remove('hover');
$('drop').ondrop=e=>{
  $('drop').classList.remove('hover');
  const file=e.dataTransfer.files[0];
  if (file) selectFile(()=>file);
};
$('local').onclick=()=>selectFile(async()=>{
  const response=await fetch('retro506.r506',{cache:'no-store'});
  if (!response.ok) throw Error('未找到本地构建，请先运行 build.py 或选择文件');
  return response.blob();
});
$('confirm').onchange=render;
$('run').onclick=()=>task(async()=>{
  const {exchange,state}=session;
  if (state.updating) return;
  await api.run(exchange);
  await reconnect(state.uid,false);
});
$('cancel').onclick=()=>{ cancelled=true; };
$('upgrade').onclick=()=>task(async()=>{
  const {exchange,state}=session;
  if (!state.loader) {
    await api.enter(exchange);
    return reconnect(state.uid,true);
  }
  cancelled=false;
  writing=true;
  progress(0);
  render();
  tell('正在写入','请保持连接。写入结束后，设备会校验固件并重启。');
  try {
    expected=await api.install(exchange,pkg,state,(pos,total)=>{
      progress(Math.floor(99*pos/total));
      if (pos===total) {
        $('cancel').hidden=true;
        tell('正在核验','等待设备完成 Flash 校验。');
      }
    },()=>cancelled);
  } catch (e) {
    if (session) {
      try { session.state=await api.info(exchange); } catch { await close(); }
    }
    const retry=session?'点「写入固件」从头重试。':'请重新连接 Retro 506 Loader，写入完整升级包。';
    throw Error((cancelled?'已停止写入':e.message)+'。'+retry);
  } finally {
    writing=false;
    render();
  }
  await reconnect(state.uid,false);
});
window.addEventListener('beforeunload',e=>{
  if (writing) { e.preventDefault(); e.returnValue=true; }
});
render();
