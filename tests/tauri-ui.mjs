import assert from 'node:assert/strict';
import {setTimeout as delay} from 'node:timers/promises';
// Use the disposable Chromium profile launched by tauri-ui.sh.
let page;
for (let attempt=0;attempt<80 && !page;attempt++){
  try {
    const pages = await (await fetch('http://127.0.0.1:' + process.argv[2] + '/json/list')).json();
    page = pages.find(p => p.type === 'page' && p.url === 'about:blank');
  } catch { /* DevTools can publish its port before accepting connections. */ }
  if(!page)await delay(125);
}
assert.ok(page, "No test page");
const ws=new WebSocket(page.webSocketDebuggerUrl);
await new Promise(r=>ws.addEventListener('open',r,{once:true}));
const pending=new Map();
let id=0;
ws.addEventListener('message',e=>{const m=JSON.parse(e.data); pending.get(m.id)?.(m);pending.delete(m.id);});
async function call(method,params={}) {
  const requestId=++id;
  const r=await new Promise(resolve=>{pending.set(requestId,resolve);ws.send(JSON.stringify({id:requestId,method,params}));});
  if(r.error) throw Error(r.error.message);
  return r.result;
}
const ev=async expression=>{
  const r=await call('Runtime.evaluate',{expression,returnByValue:true});
  if(r.exceptionDetails) throw Error(JSON.stringify(r.exceptionDetails));
  return r.result.value;
};
async function until(expression) {
  for(let i=0;i<80;i++){const value=await ev(expression);if(value)return value;await delay(100);}
  throw Error('Timed out: '+expression);
}
try {
await call('Page.enable');
await call('Page.addScriptToEvaluateOnNewDocument',{source:`
localStorage.lang='ru';
const s={configured:false,code:'',mode:'',phase:'idle',detail:'',route:'',
game:'',room:'',installed:false,running:false,loaded:false,binding:false,eos:false,
firewall:'',packets:[0,0,0],lan:'',custom:false,launched:false};
let initial=true;
window.mockStatus=s;
window.q=sel=>document.querySelector(sel);
window.setInput=v=>{
  const field=q('#invite');
  Object.getOwnPropertyDescriptor(HTMLInputElement.prototype,'value').set.call(field,v);
  field.dispatchEvent(new Event('input',{bubbles:true}));
};
window.__TAURI_INTERNALS__={invoke:async(command,args)=>{
  if(command==='snapshot'){
    if(initial){initial=false;throw Error('temporary')}
    if(window.hold){
      window.hold=false;
      const previous={...s};
      return new Promise(resolve=>window.release=()=>resolve(previous));
    }
    return {...s};
  }
  if(command==='locate') s.game='C:/Games/SR2_pc.exe';
  if(command==='import_settings'){
    Object.assign(s,{configured:true,code:'1'.repeat(32),custom:true});
    return true;
  }
  if(command==='start') Object.assign(s,{phase:'waiting',detail:'',mode:args.role,eos:true,
    friend:args.friend,room:args.role==='create'?'ABCDEFGHJKLM':''});
  if(command==='action'&&args.name==='test')s.lan='ok 45';
  if(command==='stop')Object.assign(s,{phase:'idle',room:'',eos:false,lan:''});
}};
`});
await call('Page.navigate',{url:'http://127.0.0.1:' + process.argv[3] + '/'});
const click=sel=>ev('q('+JSON.stringify(sel)+').click()');
await until('!!window.q && !!q(".locate")');
assert.equal(await ev('q(".create").disabled'),true);
assert.equal(await ev('q("link[rel=icon]").getAttribute("href")'),'/favicon.png');
await click('.locate');
await until('!q(".locate")');
await click('.settings-button');
await until('q("dialog").open');
assert.equal(await ev('q("dialog details").open'),false);
await click('dialog [aria-label="Language"]');
await until('document.documentElement.lang==="en"');
await click('dialog [aria-label="Language"]');
await click('dialog summary');
await click('dialog details button');
await until('!q("dialog").open && !q(".create").disabled');
assert.equal(await ev('document.body.innerText.includes("eos.ini")'),false);
await ev('setInput("ABCD-0000-JKLM")');
assert.equal(await ev('q("form button").disabled'),true);
await ev('setInput("abcd-efgh-jklm");window.hold=true');
await until('!!window.release');
await click('form button');
await until('q("h1").textContent==="Ожидаем друга"');
await ev('window.release()');
await delay(100);
assert.equal(await ev('q("h1").textContent'),"Ожидаем друга");
assert.equal(await ev('mockStatus.friend'),'ABCDEFGHJKLM');
await click('.session button:last-child');
await until('!!q(".create")');
await click('.diagnostics summary');
for(let i=0;i<20;i++){
  const host=i%2===0;
  await click(host?'.create':'form button');
  await until('!!q(".session")');
  assert.equal(await ev('mockStatus.mode'),host?'create':'enter');
  if(host)assert.equal(await ev('q(".code strong").textContent'),'ABCD-EFGH-JKLM');
  if(i%4<2){
    await ev('Object.assign(mockStatus,{phase:"error",detail:"missing",room:""})');
    await until('q(".content [role=alert]")?.textContent.includes("Комната не найдена")');
  }else{
    await ev('Object.assign(mockStatus,{phase:"connected",route:"direct",rtt:37,packets:[77,19,1]})');
    await until('q(".state").textContent==="Напрямую (P2P)"');
    assert.equal(await ev('q(".diagnostics p").textContent.includes("77")'),true);
    assert.equal(await ev('q(".diagnostics dl").innerText.includes("37 мс")'),true);
    await click('.diagnostics button');
    await until('q(".diagnostics").innerText.includes("45 мс")');
    await ev('Object.assign(mockStatus,{route:"relay",rtt:null})');
    await until('q(".state").textContent==="Через Epic"');
    assert.equal(await ev('q(".diagnostics dl").innerText.includes("37 мс")'),false);
    await click('.session button:last-child');
  }
  await until('!!q(".create") && !q(".create").disabled');
}
await call('Emulation.setEmulatedMedia',{features:[{name:'prefers-reduced-motion',value:'reduce'}]});
assert.equal(await ev('getComputedStyle(q(".packet")).animationName'),'none');
await call('Emulation.setDeviceMetricsOverride',{width:560,height:580,deviceScaleFactor:1,mobile:false});
assert.equal(await ev('document.documentElement.scrollWidth<=innerWidth'),true);
console.log("RU/EN settings, stale polling, invite validation, 20 cycles with 10 simulated errors, LAN checks and reduced motion passed");
} finally {ws.close()}
