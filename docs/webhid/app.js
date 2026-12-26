'use strict';

const $ = id => document.getElementById(id);
const api = Retro506;
if (location.hash==='#powerTest') $('powerTest').open=true;
if (location.hash==='#wakeTest') $('wakeTest').open=true;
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
const timerModes=['calc','clock'];
function timerControls(app) {
  const supportedTimers=app && session.state.version>=0x01020b;
  const locked=!supportedTimers || !session.timers || session.menu || busy;
  $('saveTimers').disabled=locked || !session.timersDirty;
  for(const mode of timerModes) {
    const minutes=$(mode+'Minutes'), never=$(mode+'Never');
    if(!supportedTimers) { minutes.value=''; never.checked=false; }
    never.disabled=locked;
    minutes.disabled=locked || never.checked;
  }
  $('timersHint').textContent=!app?'Connect a board running v1.2.11 or later.':
    !supportedTimers?'Install v1.2.11 or later from Firmware to set these timers.':
    !session.timers?'Waiting for timer settings. Click Refresh to retry.':
    'Battery only · 1–999 minutes. Never keeps the display on until you press OFF.';
}
async function readTimers(c,force) {
  if (c.state.version<0x01020b || c.menu) return;
  if (!force && (c.timersDirty || Date.now()-(c.timerRead || 0)<5000)) return;
  c.timerRead=Date.now();
  const text=await sendText('AUTO_OFF');
  if(session!==c) return;
  const match=/^CALC=(\d{1,3}) CLOCK=(\d{1,3})$/.exec(text);
  if(!match) {
    c.timers=null;
    timerControls(true);
    throw Error('Could not read auto power off settings. Click Refresh to retry.');
  }
  c.timers=match.slice(1).map(Number);
  if(!c.timersDirty) {
    timerModes.forEach((mode,i)=>{
      $(mode+'Never').checked=c.timers[i]===0;
      $(mode+'Minutes').value=c.timers[i] || '';
    });
  }
  timerControls(true);
}
$('autoOff').oninput=e=>{
  if(!session?.timers || busy || session.menu) return;
  const mode=timerModes.find(m=>e.target.id===m+'Never');
  if(mode && !e.target.checked && !$(mode+'Minutes').value)
    $(mode+'Minutes').value=session.timers[timerModes.indexOf(mode)] || 2;
  session.timersDirty=true;
  timerControls(true);
};
$('autoOff').onsubmit=e=>{
  e.preventDefault();
  if($('saveTimers').disabled) return;
  const wanted=timerModes.map(mode=>$(mode+'Never').checked?0:$(mode+'Minutes').valueAsNumber);
  task(async()=>{
    const c=session;
    if(wanted.some((n,i)=>!Number.isInteger(n) || (n<1 && !$(timerModes[i]+'Never').checked) || n>999)) throw Error('Enter whole minutes from 1 to 999, or choose Never.');
    if(!c?.timers || c.menu || await sendText('AUTO_OFF '+wanted.join(' '))!=='OK') throw Error('Close the device menu and try saving again.');
    if(session!==c) throw Error('Reconnect the board to verify the timers.');
    c.timersDirty=false;
    await readTimers(c,true);
    if(session!==c || wanted.some((n,i)=>c.timers[i]!==n)) throw Error('The saved timers did not match. Refresh the board.');
    note('Auto power off settings saved and verified.','good');
  });
};

function soundControls(app) {
  const supported=app && session.state.version>=0x01020f;
  const sound=supported?session.sound:undefined;
  $('keySound').disabled=busy || sound===undefined || !!session?.menu;
  $('keySound').textContent=sound===undefined?'—':sound?'ON':'OFF';
  $('keySound').setAttribute('aria-checked',String(!!sound));
  $('soundHint').textContent=!supported?'Connect a board running v1.2.15 or later.':
    sound===undefined?'Waiting for device settings. Click Refresh to retry.':
    'A short tone plays on each press. Sound, brightness, time zone and timers are saved in Flash.';
}
async function readSound(c,force) {
  if (c.menu || c.state.version<0x01020f || (!force && Date.now()-(c.soundRead||0)<5000)) return;
  const reply=await sendText('BEEP?');
  if (session!==c) return;
  c.soundRead=Date.now();
  c.sound=reply==='ON'?true:reply==='OFF'?false:undefined;
  soundControls(true);
}
$('keySound').onclick=()=>task(async()=>{
  const on=!session.sound;
  await command(on?'BEEP ON':'BEEP OFF');
  if (session?.sound!==on) throw Error('Could not verify the sound setting. Click Refresh.');
  note(on?'Key sound enabled and saved.':'Key sound muted and saved.','good');
});
function saveControls(app) {
  const supported=app && session.state.version>=0x010213;
  const slots=supported && session.slots;
  const locked=busy || !slots || session.menu || ['LOW','NO_ROM'].includes(slots.status);
  for (const row of document.querySelectorAll('#calcStates [data-slot]')) {
    const n=Number(row.dataset.slot);
    const active=slots && slots.boot===n, present=slots && slots.saved[n];
    row.classList.toggle('startup',!!active);
    row.querySelector('small').textContent=!slots?'—':active?'At startup':present?'Saved':'Empty';
    for (const button of row.querySelectorAll('button')) {
      const save=button.dataset.op==='SAVE';
      button.disabled=!!(locked || (save ? slots.status!=='READY' : !present));
      if (save) button.textContent=present?'Replace':'Save';
    }
  }
  $('slotsHint').textContent=!supported?'Connect a board running v1.2.19 or later.':
    session.menu?'Close the board menu to manage saves.':
    !slots?'Waiting for slot status. Click Refresh to retry.':
    slots.status==='LOW'?'Charge the battery before changing slots.':
    slots.status==='NO_ROM'?'This board needs a calculator ROM.':
    slots.status==='INIT'?'Open Calculator to start a calculation before saving.':
    (keypad || $('mode').textContent==='CLOCK')?'Save and load use the paused calculator. Switch to Calculator to see it.':
    'Save or load a slot to restore it at every power-up. Standby keeps your current calculation.';
}
async function readSlots(c,force) {
  if (c.menu || c.state.version<0x010213 ||
      (!force && Date.now()-(c.slotRead||0)<(c.slots?.status==='INIT'?1000:5000))) return;
  c.slotRead=Date.now();
  c.slots=null;
  const reply=await sendText('STATE?');
  if (session!==c) return;
  const match=/^S1=([01]) S2=([01]) BOOT=([012]) (READY|INIT|LOW|NO_ROM)$/.exec(reply);
  if (match) c.slots={saved:[false,!!+match[1],!!+match[2]],boot:+match[3],status:match[4]};
  saveControls(true);
}
$('calcStates').onclick=e=>{
  const button=e.target.closest('button[data-op]');
  if (!button || button.disabled) return;
  const slot=Number(button.closest('[data-slot]').dataset.slot), op=button.dataset.op;
  task(async()=>{
    const c=session;
    if (!c?.slots || c.menu) return;
    const other=3-slot;
    const verb=op==='SAVE'?(c.slots.saved[slot]?'Replace slot ':'Save the calculator in slot '):
      op==='LOAD'?'Replace the current calculation with slot ':'Clear slot ';
    const effect=op!=='CLEAR'?'It will load at every power-up.':
      c.slots.saved[other]?'Slot '+other+' will load at power-up.':'The calculator will start fresh at power-up.';
    if (!confirm(verb+slot+'? '+effect)) return;
    const expectedBoot=op==='CLEAR'?(c.slots.saved[other]?other:0):slot;
    const otherSaved=c.slots.saved[other];
    const result=await sendText('STATE '+op+' '+slot);
    if (session!==c) throw Error('Reconnect to check the slots.');
    await snapshot();
    if (result!=='OK') throw Error('Slot operation failed. Release all keys and check the battery and device menu.');
    if (session!==c || !c.slots || c.slots.boot!==expectedBoot ||
        c.slots.saved[slot]!== (op!=='CLEAR') || c.slots.saved[other]!==otherSaved)
      throw Error('Slot status unconfirmed. Click Refresh to check.');
    note('Slot '+slot+' '+({SAVE:'saved',LOAD:'loaded',CLEAR:'cleared'})[op]+'. '+effect,'good');
  });
};
function preferenceControls(app) {
  saveControls(app);
  soundControls(app);
  timerControls(app);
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
    if (!/^[+-]\d{2}$/.test(offset) || +offset<-12 || +offset>14) throw Error('The device returned an invalid UTC offset.');
    c.zone=Number(offset);
    c.zoneRead=Date.now();
  }
  if (session!==c) return;
  if (wasInMenu && !c.menu) c.timersDirty=false;
  await readTimers(c,force || (wasInMenu && !c.menu));
  if (session!==c) return;
  await readSound(c,force || (wasInMenu && !c.menu));
  if (session!==c) return;
  await readSlots(c,force || (wasInMenu && !c.menu));
  if (session!==c) return;
  const current=clockText(r[6],r[7],r[8]);
  $('currentTime').textContent=c.rtc?displayTime(current):'HH-MM-SS';
  $('currentZone').textContent=c.modern?zoneText(c.zone):'Legacy firmware';
  c.brightness=r[4];
  if (!changeLevel) {
    $('brightness').value=c.brightness;
    $('level').textContent=r[4]+'%';
  }
  if (!changeZone && c.modern) $('zone').value=hourCode(c.zone);
  if (!changeTime && document.activeElement!==$('manualTime') && c.rtc) $('manualTime').value=current;
  $('lightHint').textContent=(r[1]&8)?'Low battery. The display is limited to 25% brightness.':'Adjust in 5% steps. Release the slider to save.';
  if (wasInMenu!==c.menu || hadRtc!==c.rtc) {
    render();
    if (c.menu) note('Device menu open. Press = to save or ON/C to cancel.');
    else if (!c.modern) note('Update to v1.2.0 or later to set the time zone and sync with your computer.','warn');
    else if (!c.rtc) note('The device clock is unavailable.','warn');
    else note('Device settings loaded.','good');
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
  if (session.zone!==zone) throw Error('The time zone did not match. Refresh the device status.');
  note(integral?'Time and zone synced · '+zoneText(zone):
    'Your computer uses a fractional offset. Time synced in '+zoneText(zone)+' using the device time zone.','good');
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
    if (session.brightness!==Number(value)) throw Error('The saved brightness differs from the requested value.');
    note('Brightness saved at '+value+'%.','good');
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
  if (session.zone!==Number(zone)) throw Error('The saved time zone differs from the requested value.');
  note('Zone set to '+zoneText(session.zone)+'. Device time adjusted.','good');
});
$('saveTime').onclick=()=>task(async()=>{
  let value=$('manualTime').value;
  if (value.length===5) value+=':00';
  if (!/^\d\d:\d\d:\d\d$/.test(value)) throw Error('Enter valid hours, minutes and seconds.');
  if (changeZone && +$('zone').value!==session.zone) throw Error('Click Set zone before setting local time.');
  changeTime=false;
  await command('TIME '+value);
  note('Device time set to '+displayTime(value)+'.','good');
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
      if (session===conn) note(e.message||'Could not read the device. Reconnect and try again.','warn');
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
let ramProgram=null;
function ramControls(app) {
  const ready=app && !expected && !waiting && session.state.version>=0x01020f && !session.menu;
  $('ramSelect').disabled=!ready || busy;
  $('ramRun').disabled=!ready || busy || !ramProgram;
  if (!busy && ready && !ramProgram && !$('ramInfo').dataset.status)
    $('ramInfo').textContent='Choose a local RAM program to check its vectors and CRC32.';
}
$('ramSelect').onclick=()=>$('ramFile').click();
$('ramFile').onchange=e=>{
  const file=e.target.files[0];
  e.target.value='';
  if (!file) return;
  task(async()=>{
    ramProgram=null;
    $('ramInfo').dataset.status='file';
    $('ramInfo').textContent='Check that the binary is linked for Retro 506 RAM.';
    if (file.size>api.ramLimit) throw Error('The RAM program exceeds 14 KiB.');
    const raw=new Uint8Array(await file.arrayBuffer());
    const {body,crc}=api.parseRam(raw);
    ramProgram={raw,name:file.name};
    progress(0);
    tell('RAM file ready','Use Run in RAM below to start this program.');
    $('ramInfo').textContent=file.name+' · '+body.length+' B · CRC32 '+api.hex(crc);
  });
};
$('ramRun').onclick=()=>task(async()=>{
  const {exchange,state}=session;
  if (!ramProgram || !confirm('Run '+ramProgram.name+' on this board? Only run trusted code. USB will disconnect and the current calculation will be lost.')) return;
  const result=$('ramInfo');
  try {
    const crc=await api.runRam(exchange,ramProgram.raw,state,(n,size)=>{
      progress(Math.floor(99*n/size));
      result.textContent='Transferring '+n+' / '+size+' bytes';
    });
    ramProgram=null;
    progress(100);
    result.textContent='CRC32 '+api.hex(crc)+' verified. Start requested. Reconnect after reset.';
    await close();
    tell('RAM program accepted','USB disconnects when the program starts. Reconnect after the board resets.','good');
  } catch (e) {
    progress(0);
    result.textContent='Start unconfirmed. Check the board before retrying.';
    throw e;
  }
});
function render() {
  const s=session?.state;
  const app=s && !s.loader;
  $('idlePanel').hidden=!app || s.version<0x01020e;
  if ($('idlePanel').hidden) {
    $('idleStats').hidden=$('idlePower').hidden=true;
    $('idleReport').value='';
    $('probeHint').hidden=true;
    $('idleDetails').open=false;
    $('idleHint').textContent='';
  }
  preferenceControls(app);
  ramControls(app);
  $('status').textContent=app?'Connected':s?'Update mode':'Disconnected';
  $('status').className=app?'online':s?'loader':'';
  $('version').textContent=s?.valid?'v'+api.version(s.version):s?'Recovery needed':'—';
  $('connect').textContent=session?'Disconnect':waiting?'Connect '+names[+waiting.loader]:'Connect device';
  $('connect').disabled=busy || !supported;
  for (const id of ['clock','keypad','refresh','calc']) $(id).disabled=busy || !app;
  $('calc').disabled ||= !s?.rom;
  if (session?.menu) for (const id of ['clock','calc','keypad']) $(id).disabled=true;
  const locked=busy || !!expected;
  $('drop').disabled=$('local').disabled=$('file').disabled=$('confirm').disabled=locked;
  Releases.lock(locked);
  $('powerRow').hidden=!app || s.version<0x010204;
  $('run').hidden=!s?.loader || !s.valid || writing || s.updating;
  $('run').disabled=busy;
  $('cancel').hidden=!writing;
  $('upgrade').textContent=writing?'Writing…':s?.loader?'Write firmware':'Enter update mode';
  $('upgrade').disabled=busy || !s || session.menu || !pkg || (pkg.overlapsState && !$('confirm').checked);
  if (!app) {
    $('batteryClock').textContent='—';
    showKeypadTest(false);
    showPcMap(null);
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
    const detail=error.name==='NotAllowedError'?'Select a device in the browser.':error.message;
    tell('Action incomplete', detail,'warn');
  } finally { busy=false; render(); }
}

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
  if (!device || !matches(device)) throw Error('Select Retro 506 or Retro 506 Loader.');
  const conn=link(device);
  try {
    await device.open();
    const s=conn.state=await api.info(conn.exchange);
    if (s.loader!==(device.productId===2) || (waiting && (waiting.uid!==s.uid || waiting.loader!==s.loader)))
      throw Error('Reconnect the same device to continue.');
    conn.modern=s.version>=0x010200;
    session=conn;
    waiting=null;
    if (s.loader) {
      panel(true);
      expected=null;
      tell(s.valid?'Ready to update':'Ready for recovery',
           s.valid?'Check the package and click Write firmware. The previous application cannot be restored automatically.':'Application verification failed. Choose a complete, trusted package and write it again.',s.valid?'':'warn');
      return;
    }
    if (expected) {
      const wanted=expected;
      expected=null;
      api.verify(wanted,s);
      progress(100);
      tell('Update complete','Reconnected to the same device and verified the version, size and CRC32.','good');
    } else tell('Device connected',pkg?'Check the version, then enter update mode.':'Choose a listed version or a local package.');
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
  tell(expected?'Flash verified':'Waiting for restart','Looking for '+names[+loader]+'…');
  const deadline=Date.now()+(loader?5500:45000);
  while(Date.now()<deadline) {
    await sleep(450);
    const found=(await navigator.hid.getDevices()).filter(d=>matches(d) && d.productId===(loader?2:1));
    if (found.length===1) {
      try { await open(found[0]); return; }
      catch(e) { if (session) throw e; }
    }
  }
  tell(loader?'Connect the loader':expected?'Flash verified · Reconnect to verify version':'Reconnect to verify',
       loader?'Click Connect Retro 506 Loader and allow it in the browser.':
       'Keep battery power, unplug USB for 10 seconds, then reconnect and select Retro 506. Check the version before another write.');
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
function showPcMap(r) {
  const legacyVolume=session?.state.version===0x010211;
  const mapVersion=legacyVolume?'v1.2.17':'v1.2.18';
  if ($('pcMapVersion').textContent!==mapVersion) {
    $('pcMapVersion').textContent=mapVersion;
    $('mPlusAction').textContent=legacyVolume?'Volume +':'Volume −';
    $('rmAction').textContent=legacyVolume?'Volume −':'Volume +';
  }
  const active=r && session?.state.version>=0x010211 && (r[1]&32) && !(r[1]&64);
  $('lockStatus').hidden=!active;
  for (const el of document.querySelectorAll('[data-lock]')) {
    const lit=!!(active && (r[5]&Number(el.dataset.lock)));
    el.classList.toggle('lit',lit);
    if (el.parentElement.id==='lockStatus') el.setAttribute('aria-label',el.textContent+(lit?' on':' off'));
  }
  // Reference K1..K40 runs down each four-row matrix column.
  for (const el of document.querySelectorAll('#pcMap [data-key]')) {
    const n=Number(el.dataset.key)-1;
    el.classList.toggle('pressed',!!(active && (r[9+(n>>2)]&(1<<(n&3)))));
  }
}

function showKeypadTest(active) {
  const field=$('keypadTest');
  field.parentElement.hidden=!active;
  if (!active) field.value='';
}
$('copyIdle').onclick=async()=>{
  const field=$('idleReport');
  try {
    await navigator.clipboard.writeText(field.value);
    $('copyIdle').textContent='Copied';
  } catch {
    field.select();
    $('copyIdle').textContent='Press Ctrl+C to copy';
  }
};
function showPower(conn,{IDLE,IDLEWHY,POWER,USBV,USBX,USBLOG,USBPIN,USBCHK,WAKE}) {
  const hw=/^MHz=\d+ BAT_MHz=(\d+) STOP=(\d+) EXTI=(\d+)$/.exec(POWER);
  const pin=/^PB5=[01] BOOT=([01]) H=(\d+) L=(\d+) OFF=(\d+) MAX=(\d+)$/.exec(USBV);
  const ms=/ MS=(\d+)$/.exec(USBX);
  const field=(id,text)=>{
    $(id).parentElement.hidden=text===undefined;
    $(id).textContent=text ?? '';
  };
  const probe=/^REF=([012]) TEST=([012]) N=(\d+) GAP=(\d+) CR=(\d+) ODR=([01])$/.exec(USBPIN);
  const wake=/^SRC=([0-3]) IRQ=(\d+) REJECT=(\d+) ROW=(\d+)$/.exec(WAKE);
  const check=/^PC=(\d+) DC=(\d+) UP=(\d+) MS=(\d+) EXT=(\d+)$/.exec(USBCHK);
  $('idlePower').hidden=!hw && !pin && !ms && !probe && !wake && !check;
  field('powerChecks',check ? check[1]+' / '+check[2] : undefined);
  field('powerDrops',check?.[3]);
  field('powerDelay',check && check[3]!=='0' ? check[4]+' ms' : undefined);
  field('powerHeld',check?.[5]);
  field('wakeSource',wake ? ['None','ON/C','S1','USB sense'][wake[1]] : undefined);
  field('wakeRejected',wake?.[3]);
  const mask=Number(wake?.[4]);
  const columns=Array.from({length:10},(_,i)=>i).filter(i=>mask&(1<<i));
  field('wakeRow',wake && wake[3]!=='0' ? (mask&1024?'ROW1 held low':
    columns.map(i=>i===5?'K21 · F↔E':i===9?'K37 · ON/C':'K'+(4*i+1)).join(', ') || 'No contact') : undefined);
  field('suspendMax',probe ? probe[4]+' ms' : undefined);
  field('pinSample',probe ? ['Pending','Low','High'][probe[1]]+' / '+['Untested','Low','High'][probe[2]] : undefined);
  $('probeHint').hidden=!probe && !check;
  $('probeHint').textContent=check ?
    (check[3]!=='0' ? 'Battery power was detected after releasing D+. The delay excludes the initial wait for USB traffic to stop.' :
     check[5]!=='0' ? 'External power was still present during a D+ check. This is normal on a charger. See PB5 edges for later cable changes.' :
     'No completed D+ checks since startup. A direct change on PB5 can switch the board to battery power without a check.') :
    !probe ? '' :
    probe[1]==='2' ? 'PB5 rose with USB active. The board skipped the suspend test. Check the connection to Q1.' :
    probe[2]==='2' ? 'PB5 rose with the internal pull-up during suspend. Check the battery interval and automatic sleep count.' :
    probe[2]==='1' ? 'PB5 stayed low during the internal pull-up test. Check the PB5 edges and last battery clock after reconnecting.' :
    'No pull-up test during suspend. A normal VBUS drop can occur before the 500 ms test window.';
  field('awakeTime',ms ? Math.floor(Number(ms[1])/1000)+' s' : undefined);
  field('batteryClock',hw ? (hw[1]==='0'?'No sample':hw[1]+' MHz') : undefined);
  field('hwStops',hw?.[2]);
  field('hwWake',hw?.[3]);
  field('pb5Edges',pin ? pin[2]+' / '+pin[3] : undefined);
  field('pb5Duration',pin ? (pin[3]==='0'?'None':pin[4]+' ms') : undefined);
  const timers=conn.timers;
  $('idleReport').value=[
    'v'+api.version(conn.state.version)+' '+$('mode').textContent+' MENU='+Number(!!conn.menu),
    timers && 'AUTO_OFF CALC='+timers[0]+' CLOCK='+timers[1],
    ...Object.entries({IDLE,IDLEWHY,POWER,USBV,USBX,USBLOG,USBPIN,USBCHK,WAKE})
      .filter(([,value])=>value!==undefined).map(([key,value])=>key+' '+(value||'unavailable'))
  ].filter(Boolean).join('\n');
  $('copyIdle').textContent='Copy report';
  if (hw && hw[1]!=='0')
    return 'Battery power was detected, but the idle log is empty. Check the device menu and the last PB5 high interval.';
  if (hw && pin && pin[1]==='0' && pin[2]==='0')
    return 'No battery sample since boot. PB5 stayed low, so the timer stayed paused. If the display stayed on while unplugged, compare the awake time with the time unplugged. A reset clears this history.';
  return 'No idle log available. A reset clears the log. Check the standby report before resetting or updating.';
}
async function readIdle(conn) {
  // IDLE is empty both after a reset and when the timer never ran.
  // These independent, read-only counters are useful in both cases.
  const report={};
  try {
    for (const cmd of ['IDLE','POWER','USBV','USBX','USBLOG','USBPIN','WAKE','USBCHK','IDLEWHY']) {
      if ((cmd==='USBPIN' || cmd==='WAKE') && ![0x010215,0x010216].includes(conn.state.version)) continue;
      if (cmd==='USBCHK' && conn.state.version!==0x010216) continue;
      if (cmd==='IDLEWHY' && (conn.state.version<0x010214 || report.IDLE==='NONE')) continue;
      if (session!==conn) return;
      report[cmd]=await sendText(cmd);
    }
  } catch { /* Keep partial evidence. A transport timeout must end this batch. */ }
  if (conn!==session) return;
  const line=report.IDLE, detail=report.IDLEWHY;
  const emptyHint=showPower(conn,report);
  const valid=/^(CALC|CLOCK) \d{1,3} \d{1,7}( \d{1,5}){6}$/.test(line);
  $('idleStats').hidden=!valid;
  if (!valid) {
    $('idleHint').textContent=line==='NONE'?
      emptyHint:
      'Session unavailable. Click Refresh to retry.';
    return;
  }
  const [mode,...fields]=line.split(' ');
  const [minutes,peak,filtered,keys,usb,changes,auto,manual]=fields.map(Number);
  $('idleMode').textContent=(mode==='CALC'?'Calculator':'Clock')+' · '+(minutes?minutes+' min':'Never');
  $('idlePeak').textContent=peak+' s';
  $('idleStops').textContent=auto+' / '+manual;
  $('idleKeys').textContent=keys+' / '+filtered;
  $('idleUsb').textContent=usb;
  $('idleChanges').textContent=changes;
  $('idleHint').textContent=!minutes?'Auto power off was disabled in this mode.':
    auto?'The timer requested sleep. Check Stop exits for hardware activity.':
    'No automatic sleep request recorded.';
  const why=/^AGE=(\d+) IDLE=(\d+) KEY=(\d+) HELD=(\d+) MS=(\d+)$/.exec(detail);
  for (const id of ['idleAge','idleKey','idleHeld']) $(id).parentElement.hidden=!why;
  if (why) {
    const [age,last,key,held,ms]=why.slice(1).map(Number);
    const keyName=n=>{
      const label=document.querySelector('#pcMap [data-key="'+n+'"] b')?.textContent;
      return label?'K'+n+' · '+label:'—';
    };
    $('idleAge').textContent=age+' s / '+last+' s';
    $('idleKey').textContent=keyName(key);
    $('idleHeld').textContent=held?keyName(held)+' · '+(ms<1000?ms+' ms':Math.floor(ms/1000)+' s'):'—';
    if (minutes && !auto && held && ms>=minutes*60000)
      $('idleHint').textContent=keyName(held)+' stayed down for at least one full timer interval. Check that contact.';
  }
}

async function snapshot(force=true) {
  const conn=session;
  const view=await conn.device.receiveFeatureReport(0);
  let r=new Uint8Array(view.buffer,view.byteOffset,view.byteLength);
  if (r.length===33 && r[0]===0) r=r.subarray(1);
  if (r.length!==32 || r[0]!==1 || session!==conn) throw Error('Could not read device status.');
  keypad=!!(r[1]&32);
  showKeypadTest(keypad && !(r[1]&64));
  showPcMap(r);
  const flags=['LRN','STAT','M','E','GRAD','RAD','DEG'].filter((_,i)=>r[31]&(1<<i));
  const pcMode=conn.state.version>=0x010210 && (r[1]&1)?'CLOCK · PC':'PC';
  $('mode').textContent=(r[1]&64)?'SET':keypad?pcMode:(r[1]&1)?'CLOCK':['CALC',...flags].join(' · ');
  $('rom').textContent=r[1]&2?'Loaded':'Absent';
  const mv=r[2]+256*r[3];
  $('voltage').textContent=mv?(mv/1000).toFixed(2)+' V':'Measuring…';
  $('keypad').setAttribute('aria-checked',String(keypad));
  $('keypad').textContent=keypad?'ON':'OFF';
  display(r.subarray(19));
  await readPreferences(r,force);
  if (force && session===conn && conn.state.version>=0x01020e) await readIdle(conn);
  else if (force && session===conn && conn.state.version>=0x010204) {
    const power=await sendText('POWER').catch(()=>'');
    if (session!==conn) return;
    const mhz=power.match(/\bBAT_MHz=(\d+)\b/);
    if (session===conn) $('batteryClock').textContent=Number(mhz?.[1])?mhz[1]+' MHz':'—';
  }
  return r[1];
}
async function command(text) {
  if (await sendText(text)!=='OK') throw Error('Command rejected. Check the device menu and clock.');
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
    note('Disconnected. Reconnect to change settings.');
    tell('Disconnected','Reconnect the device to continue.');
    return;
  }
  const devices=await navigator.hid.requestDevice({filters:filters.filter(f=>!waiting || f.productId===(waiting.loader?2:1))});
  if (devices.filter(matches).length!==1) throw Error('Select one Retro 506 device.');
  await open(devices.find(matches));
});
if (supported) navigator.hid.addEventListener('disconnect',e=>{
  if (session?.device!==e.device) return;
  session.disconnect();
  session=null;
  if (!busy) tell('Device disconnected','Reconnect the USB cable, then click Connect device.','warn');
  render();
});
else tell('WebHID unavailable','Use desktop Chrome or Edge over HTTPS.','warn');

function selectFile(getFile,item) {
  if (expected) return;
  task(async()=>{
    pkg=null;
    progress(0);
    $('confirm').checked=false;
    $('overlap').hidden=true;
    $('drop').classList.remove('ready');
    $('filename').textContent='Choose or drop a .r506 file';
    $('meta').textContent='Checked locally on this computer';
    if(!item) Releases.local();
    const file=await getFile();
    if (!file || file.size>api.limit+28) throw Error('Choose a .r506 package that fits the application area.');
    pkg=api.parse(new Uint8Array(await file.arrayBuffer()));
    $('filename').textContent=file.name || 'retro506.r506';
    $('meta').textContent='v'+api.version(pkg.version)+'  ·  '+pkg.size+' B  ·  '+api.hex(pkg.crc);
    $('drop').classList.add('ready');
    $('overlap').hidden=!pkg.overlapsState;
    $('eraseHint').textContent=pkg.overlapsROM?'This image overwrites calculator saves, settings and ROM. I have backups.':
      pkg.overlapsSettings?'This image overwrites calculator saves and settings. I have backups.':
      'This image overwrites the calculator slots. I have a backup.';
    if (supported) tell('Package verified',!session?'Connect your device to continue.':session.state.loader?
      'Check the version and click Write firmware. Keep power connected.':'Click Enter update mode to restart as Retro 506 Loader.','good');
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
$('local').onclick=()=>$('file').click();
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
  if (!confirm('Write v'+api.version(pkg.version)+' to this board? Keep USB and power connected.')) return;
  cancelled=false;
  writing=true;
  progress(0);
  render();
  tell('Writing firmware','Keep the device connected. It will verify the firmware and restart.');
  let committing=false;
  try {
    expected=await api.install(tx=>{
      if (tx[1]===4) committing=true;
      return exchange(tx);
    },pkg,state,(pos,total)=>{
      progress(Math.floor(99*pos/total));
      if (pos===total) {
        $('cancel').hidden=true;
        tell('Verifying firmware','Waiting for the device to verify flash memory.');
      }
    },()=>cancelled);
  } catch (e) {
    if (committing) {
      expected={uid:state.uid,version:pkg.version,size:pkg.size,crc:pkg.crc};
      await close();
      waiting={uid:state.uid,loader:false};
      tell('Final confirmation missing','Reconnect Retro 506 to verify the version. If only the loader appears, reload this page and select the loader.','warn');
      return;
    }
    if (session) {
      try { session.state=await api.info(exchange); } catch { await close(); }
    }
    const retry=session?'Click Write firmware to restart from the beginning.':'Reconnect Retro 506 Loader and write the complete package.';
    throw Error((cancelled?'Write stopped.':e.message.replace(/[.]?$/,'.'))+' '+retry);
  } finally {
    writing=false;
    render();
  }
  await reconnect(state.uid,false);
});
window.addEventListener('beforeunload',e=>{
  if (writing) { e.preventDefault(); e.returnValue=true; }
});
Releases.init(item=>selectFile(()=>Releases.load(item),item));
