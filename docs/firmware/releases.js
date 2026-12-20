'use strict';
// Both pages resolve package URLs relative to this script, never from user input.
const Releases=(()=>{
  const base=new URL('.',document.currentScript.src);
  const versions=[
    {version:'1.2.9',label:'Stable',sha:'78a3ddf88fcf43a1a7d9a19d668a9001e6dea7f6a5c41abf1a7859363085739f'},
    {version:'1.2.10',label:'Power test',sha:'33003e11d37f718617537ebd518a8f419d42b8020cde155bf96775df648d7ae1'}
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
    const test=current===versions[1];
    document.getElementById('testInfo').hidden=custom || !test;
    if(test) url.searchParams.set('version',current.version);
    else url.searchParams.delete('version');
    other.search=test?'?version='+current.version:'';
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
