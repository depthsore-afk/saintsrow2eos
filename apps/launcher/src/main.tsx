import {useEffect,useRef,useState} from "react";
import {createRoot} from "react-dom/client";
import {invoke} from "@tauri-apps/api/core";
import {Activity, ArrowRight, Check, ChevronDown, Copy, FolderOpen, Gamepad2, Languages, Link2, LoaderCircle, Play, Plus, Settings2, Unplug, X} from "lucide-react";
import "./style.css";

type Status = {
  phase:string; mode:string; code:string; detail:string; route:string; rtt:number|null; room:string; game:string;
  configured:boolean; installed:boolean; running:boolean; loaded:boolean; binding:boolean;
  eos:boolean; firewall:string; packets:number[]; lan:string; custom:boolean; launched:boolean
};
const initial:Status={phase:"",mode:"",code:"",detail:"",route:"",rtt:null,room:"",game:"",configured:false,installed:false,
  running:false,loaded:false,binding:false,eos:false,firewall:"",packets:[0,0,0],lan:"",custom:false,launched:false};
const format=(text:string)=>text.match(/.{1,4}/g)?.join("-")??"";
const normalize=(text:string)=>text.toUpperCase().replace(/[ -]/g,"");
function Signal({active}:{active:boolean}){
  return <svg className={'signal '+(active?'live':'')} viewBox="0 0 216 100" aria-hidden="true">
    {Array.from({length:8},(_,i)=><g key={i} opacity={1-i*.1}>
      <ellipse cx="70" cy="50" rx={21+i*6} ry={15+i*4.7} transform="rotate(-24 70 50)"/>
      <ellipse cx="146" cy="50" rx={21+i*6} ry={15+i*4.7} transform="rotate(-24 146 50)"/>
    </g>)}
    <path d="M70 50h76" stroke="#343538" strokeDasharray="3 4"/>
    {[70,146].map(x=><circle key={x} cx={x} cy="50" r="6" fill="#26272b" stroke="white" strokeWidth="2"/>)}
    <circle className="packet" cx="70" cy="50" r="3" fill="currentColor"/>
  </svg>
}
function App(){
  const [s,set]=useState(initial), [invite,input]=useState(""), [pending,busy]=useState(false);
  const [lang,language]=useState(()=>localStorage.lang || (navigator.language.startsWith("ru")?"ru":"en"));
  const [auto,autoplay]=useState(()=>localStorage.autoplay!=="no");
  const [fix,binding]=useState(false), [legacy,classic]=useState(false), [open,settings]=useState(false);
  const [error,warn]=useState(""), [offline,stale]=useState(false), [copied,copy]=useState(false);
  const action=useRef(0), dialog=useRef<HTMLDialogElement>(null);
  const ru=lang==="ru", t=(r:string,e:string)=>ru?r:e;
  const active=["login","waiting","connected","stopping"].includes(s.phase), connected=s.phase==="connected";
  const host=["host","create"].includes(s.mode);
  const id=normalize(invite);
  const valid=legacy?/^[0-9A-F]{32}$/.test(id)&&id!==s.code.toUpperCase():/^[A-HJ-NP-Z2-9]{12}$/.test(id);
  const issue:Record<string,string>={
    closed:t("Соединение закрыто. Создайте новую комнату.","Connection closed. Create a new room."),
    ipc:t("Нет ответа от сетевого процесса. Перезапустите приложение.","The network worker did not respond. Restart the app."),
    profile:t("Не удалось открыть папку настроек Windows.","Could not open the Windows settings folder."),
    runtime:t("Не хватает файлов. Распакуйте весь архив заново.","Missing runtime files. Extract the entire archive again."),
    elevation:t("Windows не разрешила запуск сетевого моста. Повторите попытку и подтвердите запрос.","Windows did not start the network worker. Retry and accept the prompt."),
    game:t("Укажите файл SR2_pc.exe в папке игры.","Locate SR2_pc.exe in your game folder."),
    config:t("Эта сборка не настроена для сетевой игры.","This build is not configured for online play."),
    install:t("Закройте игру и проверьте доступ к её папке.","Close the game and check folder permissions."),
    running:t("Закройте игру перед подключением. Запустим её после установки связи.","Close the game before connecting. Launch it once the connection is ready."),
    foreign:t("В папке scripts другая версия мода. Сохраните её отдельно перед обновлением.","Unknown hook in scripts. Back it up outside the game before updating."),
    path:t("Выберите локальную папку игры без символических ссылок.","Select the local game folder without symbolic links."),
    binding:t("Не удалось сохранить настройку Juiced Patch.","Could not save the Juiced Patch setting."),
    missing:t("Комната не найдена. Проверьте код или попросите новый.","Room not found. Check the code or request a new one."),
    expired:t("Время ожидания истекло. Создайте новую комнату.","The invite expired. Create a new room."),
    collision:t("Этот код уже занят. Создайте комнату ещё раз.","Code already in use. Create the room again."),
    lobby:t("Комната недоступна. Проверьте код или используйте режим двух ID в параметрах.","Room unavailable. Check the code or use two-ID mode in settings."),
    adapter:t("Ошибка адаптера Wintun. Закройте другие копии Ultor Relay и повторите попытку.","Wintun error. Close other instances of Ultor Relay and retry."),
    busy:t("Дождитесь завершения предыдущего соединения.","Wait for the previous connection to close."),
    invite:t("Проверьте код друга.","Check your friend's code."),
    role:t("Один игрок создаёт игру, второй подключается.","One player must host and the other must join."),
    eos:t("Ошибка EOS. Проверьте интернет и повторите попытку.","EOS failed. Check your internet connection and retry."),
    launch:t("Запустите игру вручную через Steam или GOG.","Start the game manually from Steam or GOG."),
    clipboard:t("Выделите код и скопируйте его вручную.","Select and copy the code manually."),
    timeout:t("Сетевой мост не отвечает. Повторите подключение.","The worker timed out. Try connecting again.")
  };
  useEffect(()=>{
    let alive=true, timer=0;
    async function poll(){
      const n=action.current;
      try{
        if(n%2===0){
          const next=await invoke<Status>("snapshot");
          if(alive && n===action.current){set(next);stale(false)}
        }
      }catch{if(alive&&n===action.current)stale(true)}
      if(alive)timer=window.setTimeout(poll,450);
    }
    void poll();return()=>{alive=false;clearTimeout(timer)}
  },[]);
  useEffect(()=>{if(s.phase)void invoke("screen_ready").catch(()=>{})},[!!s.phase]);
  useEffect(()=>{document.documentElement.lang=lang;localStorage.lang=lang},[lang]);
  useEffect(()=>{if(open)dialog.current?.showModal();else dialog.current?.close()},[open]);
  useEffect(()=>{copy(false)},[s.room,s.code]);
  async function run(cmd:string,args?:Record<string,unknown>){
    if(action.current%2)return;
    action.current++;busy(true);warn("");
    try{
      const result=await invoke(cmd,args);
      if(cmd==="import_settings"&&result===true){classic(false);input("")}
      if(cmd!=="locate" && !(cmd==="import_settings"&&!result))settings(false);
      try{set(await invoke<Status>("snapshot"));stale(false)}catch{stale(true)}
    }catch(e){warn(String(e))}
    finally{action.current++;busy(false)}
  }
  function start(role:string){
    if(!s.configured && role!=="remove"){settings(true);return}
    if(role!=="id"&&!s.game){void run("locate");return}
    void run("start",{role,friend:id,binding:s.binding&&fix,autoplay:auto})
  }
  function button(value:string){
    return <button className="square" aria-label={t("Копировать","Copy")} onClick={async()=>{
      try{await navigator.clipboard.writeText(value);copy(true);setTimeout(()=>copy(false),1800)}catch{warn("clipboard")}
    }}>{copied?<Check/>:<Copy/>}</button>
  }
  const errorCode=error||(s.phase==="error"||connected?s.detail:"");
  const alert=offline||errorCode?<div role="alert">{offline?t("Статус недоступен. Повторяем…","Retrying status check…"):issue[errorCode]||t("Не удалось выполнить операцию. Повторите попытку.","Operation failed. Please retry.")}</div>:null;
  const toggle=<button className="plain" onClick={()=>language(ru?"en":"ru")} aria-label="Language"><Languages/>{ru?"RU":"EN"}</button>;
  const title=!active?t("Игра с другом","Play together"):connected?t("Связь установлена","Connected"):
    s.phase==="stopping"?t("Отключаемся","Disconnecting"):s.phase==="login"?s.mode==="remove"?t("Удаляем мод","Removing hook"):t("Подготовка","Getting ready"):
    s.detail==="recover"?t("Восстанавливаем связь","Reconnecting"):t("Ожидаем друга","Waiting for friend");
  const intro=!active?t("Создайте комнату или введите код приглашения.","Create a room or enter an invite code."):
    connected?(host?t("В игре откройте совместную кампанию и создайте игру по LAN.","In Co-op Campaign, host a LAN game."):
    t("Откройте совместную кампанию и выберите игру друга по LAN.","In Co-op Campaign, find your friend's LAN game.")):
    s.phase==="stopping"?t("Освобождаем сетевой адаптер…","Closing the network adapter…"):
    s.phase==="login"?t("Проверяем файлы и подключение…","Checking files and connection…"):
    s.room&&s.detail!=="recover"?t("Отправьте этот код только другу.","Share this code privately with your friend."):t("Проверяем двустороннюю связь…","Checking the connection both ways…");
  const route=s.route==="direct"?t("Напрямую (P2P)","Direct P2P"):s.route==="relay"?t("Через Epic","Relayed"):"—";
  const yes=t("Готово","Ready");
  const lan=s.lan.startsWith("ok ")?s.lan.slice(3)+t(" мс"," ms"):s.lan==="failed"?t("Нет ответа","No reply"):s.lan==="testing"?t("Проверка…","Testing…"):"—";
  const rtt=connected && s.rtt!=null ? s.rtt+t(" мс"," ms") : "—";
  const diagnostics=[
    [t("Игра","Game"),s.game?t("Найдена","Found"):"—"],
    [t("Мод LAN","Game hook"),s.loaded?t("Загружен","Loaded"):s.installed?t("Установлен","Installed"):t("При подключении","On connect")],
    [t("Брандмауэр","Firewall"),s.firewall==="ok"?yes:s.firewall?t("Проверьте","Check"):"—"],
    ["EOS",s.eos?yes:"—"],[t("Маршрут","Route"),connected?route:"—"],[t("Пинг (RTT)","Ping (RTT)"),rtt]
  ];
  return <main>
    <header><div className="brand"><img width="32" height="32" src="/favicon.png" alt=""/>Ultor Relay</div>
      <nav>{toggle}<button className="plain settings-button" aria-label={t("Параметры","Settings")} onClick={()=>settings(true)}><Settings2/></button></nav>
    </header>
    <article>
      <div className="hero"><div><small>SAINTS ROW 2 &nbsp; / &nbsp; CO-OP</small><h1 key={title}>{title}</h1></div><Signal active={active}/></div>
      <p className="intro" aria-live="polite">{intro}</p>
      <section className="content" key={active?"live":"start"}>
      {!s.phase?<LoaderCircle className="spin"/>:active?<div className="session">
        {s.room&&s.phase==="waiting"&&s.detail!=="recover"?<div className="code"><strong>{format(s.room)}</strong>{button(format(s.room))}</div>:
          <div className="line">{connected?<Link2/>:<LoaderCircle className="spin"/>}{connected?route:s.phase==="stopping"?t("Закрытие сеанса","Ending session"):s.eos?t("EOS подключён","EOS online"):t("Подождите…","Please wait…")}</div>}
        {connected&&!s.running&&<button className="primary" disabled={pending} onClick={()=>run("action",{name:"play"})}><Play/>{t("Запустить игру","Play")}</button>}
        {connected&&s.running&&!s.loaded&&<p>{t("Мод ещё не загружен. Если список игр пуст, проверьте ASI-загрузчик.","Game hook not detected yet. If the LAN list stays empty, check your ASI loader.")}</p>}
        {connected&&s.firewall==="failed"&&<p>{t("Проверьте правило брандмауэра в диагностике.","Check the firewall status in diagnostics.")}</p>}
        <button disabled={pending||s.phase==="stopping"} onClick={()=>run("stop")}><Unplug/>{connected?t("Отключиться","Disconnect"):t("Отмена","Cancel")}</button>
      </div>:<>
        {!s.configured&&<div className="note">{issue.config}<button onClick={()=>settings(true)}>{t("Параметры","Settings")}</button></div>}
        {!s.game&&<button className="locate" disabled={pending} onClick={()=>run("locate")}><FolderOpen/>{t("Указать SR2_pc.exe","Locate SR2_pc.exe")}</button>}
        {s.running&&<p>{issue.running}</p>}
        {s.binding&&<label className="check"><input type="checkbox" checked={fix} onChange={e=>binding(e.target.checked)}/>{t("Включить FixNetworkBinding в Juiced Patch","Enable Juiced Patch FixNetworkBinding")}</label>}
        {legacy&&<div className="line"><code>{s.code||"—"}</code>{s.code?button(s.code):<button disabled={pending} onClick={()=>start("id")}>{t("Получить ID","Get ID")}</button>}</div>}
        {!legacy&&<button className="primary create" disabled={pending||s.running||!s.configured||!s.game} onClick={()=>start("create")}><Plus/>{t("Создать комнату","Create a room")}</button>}
        {!legacy&&<div className="or">{t("или","or")}</div>}
        <form onSubmit={e=>{e.preventDefault();if(valid)start(legacy?"join":"enter")}}>
          <label htmlFor="invite">{legacy?t("ID друга","Friend ID"):t("Код комнаты","Room code")}</label>
          <div className="line"><input id="invite" value={invite} placeholder={legacy?"…":"XXXX-XXXX-XXXX"} spellCheck="false" autoComplete="off" maxLength={legacy?48:24} onChange={e=>input(e.target.value)}/>
          <button disabled={pending||s.running||!valid||!s.configured||!s.game||(legacy&&!s.code)}>{t("Войти","Join")}<ArrowRight/></button></div>
          {legacy&&<button className="primary" type="button" disabled={!s.code||!valid||pending||s.running} onClick={()=>start("host")}>{t("Создать игру по ID","Host by ID")}</button>}
        </form>
      </>}
      {!open&&alert}
      </section>
      <details className="diagnostics">
        <summary><Activity/>{t("Диагностика","Diagnostics")}<span className="state"><i className={connected?"ready":""}/>{connected?route:!s.game?t("Игра не найдена","Game missing"):s.running?t("Игра запущена","Game running"):t("Игра найдена","Game found")}</span><ChevronDown className="chevron"/></summary>
        <div className="details">
          <dl>{diagnostics.map(([k,v])=><div key={k}><dt>{k}</dt><dd>{v}</dd></div>)}</dl>
          <p>{t("Пакеты","Packets")} ↑ {s.packets[0]} &nbsp; ↓ {s.packets[1]} &nbsp; · &nbsp; {t("Отброшено","Dropped")} {s.packets[2]}</p>
          <div className="line"><button disabled={!connected||pending||s.lan==="testing"} onClick={()=>run("action",{name:"test"})}>{t("Проверить LAN","Test LAN broadcast")}</button><output aria-live="polite">{lan}</output></div>
        </div>
      </details>
    </article>
    <dialog ref={dialog} onClose={()=>settings(false)}>
      <div className="row"><h2>{t("Параметры","Settings")}</h2><button className="plain" aria-label={t("Закрыть","Close")} onClick={()=>settings(false)}><X/></button></div>
      <div className="row"><span>{t("Язык","Language")}</span>{toggle}</div>
      <div className="row"><span>{t("Запускать игру при подключении","Launch game when connected")}</span><input type="checkbox" aria-label="Autoplay" checked={auto} disabled={active} onChange={e=>{autoplay(e.target.checked);localStorage.autoplay=e.target.checked?"yes":"no"}}/></div>
      <div><div className="line"><Gamepad2/> Saints Row 2</div><p className="path">{s.game||issue.game}</p>
        <div className="row"><button disabled={active||pending} onClick={()=>run("locate")}><FolderOpen/>{t("Обзор","Locate")}</button>
        <button disabled={active||pending||!s.installed||s.running} onClick={()=>start("remove")}>{t("Удалить мод","Remove game hook")}</button></div></div>
      <details><summary>{t("Для разработчиков","Developer settings")}<ChevronDown className="chevron"/></summary>
        <p>{t("Только для собственной конфигурации EOS.","Use only for a custom EOS deployment.")}</p>
        <div className="line"><button disabled={active||pending} onClick={()=>run("import_settings")}>{t("Загрузить eos.ini","Import eos.ini")}</button>
          {s.custom&&<button disabled={active||pending} onClick={()=>run("action",{name:"reset"})}>{t("Сбросить","Reset")}</button>}</div>
        <label className="check"><input type="checkbox" disabled={active||pending} checked={legacy} onChange={e=>{classic(e.target.checked);input("")}}/>{t("Подключение по двум ID","Use two player IDs")}</label>
      </details>{open&&alert}
    </dialog>
  </main>
}
createRoot(document.getElementById("root")!).render(<App/>);
