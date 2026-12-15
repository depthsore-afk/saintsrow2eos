import assert from 'node:assert/strict';
import {setTimeout as delay} from 'node:timers/promises';
// Use the disposable Chromium profile launched by tauri-ui.sh.
const pages = await (await fetch('http://127.0.0.1:' + process.argv[2] + '/json/list')).json();
const page = pages.find(p => p.type === 'page' && p.url === 'about:blank');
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
  for(let i=0;i<30;i++){const value=await ev(expression);if(value)return value;await delay(100);}
  throw Error('Timed out: '+expression);
}
try {
await call('Page.enable');
const mock = await call('Page.addScriptToEvaluateOnNewDocument',{source:`
const status={configured: false, code:'', mode:'', phase:'idle', detail:'', route:''};
Object.defineProperty(window,'__TAURI_INTERNALS__',{value:{invoke:async (command,args)=>{
  if(command==='snapshot') return {...status};
  if(command==='import_settings') Object.assign(status,{configured:true,code:'1'.repeat(32)});
  if(command==='start') Object.assign(status,{phase:'waiting',mode:args.role});
  if(command==='stop') Object.assign(status,{phase:'idle'});
}}});
window.mockStatus=status;`});
await call('Page.navigate',{url:'http://127.0.0.1:' + process.argv[3] + '/'});
await until('document.querySelector(".content button")?.textContent === "Выбрать файл"');
assert.equal(await ev('document.querySelector("link[rel=icon]").getAttribute("href")'),'/favicon.png');
assert.equal(await ev('document.title'),'Компаньон');
await ev('document.querySelector(".settings-button").click()');
await until('!!document.getElementById("settings")');
assert.equal(await ev('getComputedStyle(document.getElementById("settings")).animationName'),'enter');
await ev('document.querySelector(".settings-button").click(); document.querySelector(".content button").click()');
await until('document.querySelector("#mine")?.value.length === 32');
await ev(`const friend=document.querySelector('#friend');
Object.getOwnPropertyDescriptor(HTMLInputElement.prototype,'value').set.call(friend,'2'.repeat(32));
friend.dispatchEvent(new Event('input',{bubbles:true}));`);
await until('document.querySelector(".actions button").disabled === false');
await ev('document.querySelector(".actions button").click()');
await until('document.querySelector("h1").textContent === "Ожидаем друга"');
assert.equal(await ev('getComputedStyle(document.querySelector(".signal"),"::after").animationName'),'pulse');
await call('Emulation.setEmulatedMedia',{features:[{name:'prefers-reduced-motion',value:'reduce'}]});
assert.equal(await ev('getComputedStyle(document.querySelector(".signal"),"::after").animationName'),'none');
await ev('Object.assign(window.mockStatus,{phase:"connected",route:"direct"})');
await until('document.querySelector("h1").textContent === "Связь установлена"');
await ev('document.querySelector(".content button").click()');
await until('!!document.querySelector("#friend")');
for(let i=0;i<20;i++){
  await ev('document.querySelectorAll(".actions button")['+(i%2)+'].click()');
  await until('document.querySelector("h1").textContent === "Ожидаем друга"');
  await ev('Object.assign(window.mockStatus,{phase:"connected",route:"relay"})');
  await until('document.querySelector("h1").textContent === "Связь установлена"');
  if(i%2){
    await ev('Object.assign(window.mockStatus,{phase:"error",detail:"Bridge exited"})');
    await until('document.querySelector("[role=alert]")?.textContent === "Bridge exited"');
  } else {
    await ev('document.querySelector(".content button").click()');
  }
  await until('document.querySelector(".actions button")?.disabled === false');
}
console.log("20 alternating host/guest UI cycles passed including 10 simulated bridge errors");
await call('Page.removeScriptToEvaluateOnNewDocument', {identifier:mock.identifier});
await call('Page.addScriptToEvaluateOnNewDocument',{source:`
const s={configured:true,code:'',mode:'',phase:'idle',detail:'',route:''};
let initial=true;
Object.defineProperty(window,'__TAURI_INTERNALS__',{value:{invoke:async (command,args)=>{
  if(command==='snapshot'){
    if(initial){initial=false;throw Error("temporary");}
    if(window.hold){
      window.hold=false;
      const previous={...s};
      return new Promise(resolve=>window.release=()=>resolve(previous));
    }
    return {...s};
  }
  if(command==='start') Object.assign(s,{phase:args.role==='id'?'login':'waiting',mode:args.role});
  if(command==='stop') Object.assign(s,{phase:'idle'});
}}});
window.mockStatus=s;`});
await call('Page.navigate',{url:'http://127.0.0.1:' + process.argv[3] + '/'});
await until('document.querySelector(".content button")?.textContent === "Отмена"');
assert.equal(await ev('document.querySelector("[role=alert]")'),null);
await ev('document.querySelector(".content button").click()');
await until('!!document.querySelector("#friend")');
await ev('window.mockStatus.code = "1".repeat(32)');
await until('document.querySelector("#mine")?.value.length === 32');
await ev(`const friend=document.querySelector('#friend');
Object.getOwnPropertyDescriptor(HTMLInputElement.prototype,'value').set.call(friend,'2'.repeat(32));
friend.dispatchEvent(new Event('input',{bubbles:true}));window.hold=true;`);
await until('!!window.release');
await ev('document.querySelector(".actions button").click()');
await until('document.querySelector("h1").textContent === "Ожидаем друга"');
await ev("window.release()");
await delay(60);
assert.equal(await ev('document.querySelector("h1").textContent'),"Ожидаем друга");
await ev('Object.assign(window.mockStatus,{phase:"error",detail:"Choose host on one PC and join on the other."})');
await until('document.querySelector("[role=alert]")?.textContent.includes("одинаковые роли")');
console.log("Initial polling retry, ID cancellation, stale snapshot and role guidance passed");
} finally { ws.close(); }
