'use strict';
// Both pages resolve package URLs relative to this script, never from user input.
const Releases=(()=>{
  const base=new URL('.',document.currentScript.src);
  const versions=[
    {version:'1.2.22',label:'Test build',sha:'d08340bc2aa563be3c41fb0791ff209e647e16411a38c4dfdc94b7c419924717',
     note:'This build checks for battery power after you unplug a computer or a charger. A sleeping computer may reconnect the device. Use clock mode for the update.'},
    {version:'1.2.21',label:'Previous',sha:'b3e2efd7071ea1f9364f9c60229dd9a507d4ff97c75f9cf86d04f68664e7160a',
     note:'Set S1 to clock mode before updating. This test build adds two save slots and a wake report. After testing F↔E on battery, open Settings and copy the standby report.'},
    {version:'1.2.18',label:'PC keys',sha:'01e1eca714b0e6569a437b09b24b118594c6e96e946d2922c95b5b8ecc021e18',
     note:'Clock mode keeps showing the time while you type. Try the lock lights and media keys. M+ lowers volume and RM raises it.'},
    {version:'1.2.12',label:'Wake test',sha:'ca58486078f19edd48255afa003800986a0f5e2f78a964fa75e2eb5ce1064ad5',
     note:'Set a calculator timer in Device controls. Unplug USB and let the calculator time out. Press ON/C once to resume, then release and press again to clear.'},
    {version:'1.2.10',label:'Power test',sha:'33003e11d37f718617537ebd518a8f419d42b8020cde155bf96775df648d7ae1',
     note:'After the update, unplug USB and set S1 to calculator mode. Compare idle and active current at the same brightness. USB keeps the CPU at 72 MHz.'},
    {version:'1.2.9',label:'Stable',sha:'78a3ddf88fcf43a1a7d9a19d668a9001e6dea7f6a5c41abf1a7859363085739f'}
  ];
  const picker=document.getElementById('versions');
  const download=document.getElementById('download');
  const other=document.getElementById('otherPage');
  const url=new URL(location.href);
  let current=versions.find(v=>v.version===url.searchParams.get('version')) || versions[0];
  function select(item) {
    const custom=!item;
    if (item) current=item;
    for(const button of picker.children)
      button.setAttribute('aria-pressed',String(button.dataset.version===item?.version));
    download.hidden=custom;
    download.href=new URL('retro506-v'+current.version+'.r506',base);
    download.textContent='Download v'+current.version+' ↓';
    const info=document.getElementById('testInfo');
    info.hidden=custom || !current.note;
    info.textContent=current.note || '';
    if(current===versions[0]) url.searchParams.delete('version');
    else url.searchParams.set('version',current.version);
    other.search='?version='+current.version;
    url.hash=location.hash;
    history.replaceState(null,'',url);
  }
  function init(onSelect) {
    for (const item of versions) {
      const button=document.createElement('button');
      button.type='button';
      button.dataset.version=item.version;
      const name=document.createElement('b');
      name.textContent='v'+item.version;
      button.append(name,document.createTextNode(item.label));
      button.onclick=()=>onSelect(item);
      picker.append(button);
    }
    select(current);
    onSelect(current);
  }
  async function load(item) {
    select(item);
    const filename='retro506-v'+item.version+'.r506';
    const response=await fetch(new URL(filename,base),{cache:'no-store',signal:AbortSignal.timeout(15000)});
    if(!response.ok) throw Error('Package unavailable. Retry or choose a local file.');
    const bytes=await response.arrayBuffer();
    const digest=new Uint8Array(await crypto.subtle.digest('SHA-256',bytes));
    if(Array.from(digest,b=>b.toString(16).padStart(2,'0')).join('')!==item.sha)
      throw Error('Package SHA-256 mismatch. Writing is disabled. Select a package again.');
    return new File([bytes],filename);
  }
  function lock(value) {
    for(const button of picker.children) button.disabled=value;
  }
  return {init,load,lock,local:()=>select(null),selected:()=>current};
})();
