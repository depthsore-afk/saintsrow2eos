import { useEffect, useRef, useState } from "react";
import { createRoot } from "react-dom/client";
import { invoke } from "@tauri-apps/api/core";
import "./style.css";

type Status = {configured: boolean; code: string; phase: string; mode: string; detail: string; route: string};
const initial: Status = {configured:false,code:"",phase:"",mode:"",detail:"",route:""};

function bridgeError(message: string) {
  if (message.startsWith("Choose host")) return "Вы выбрали одинаковые роли. Один создаёт кампанию, второй присоединяется.";
  if (message.startsWith("Peer version")) return "Установите одинаковую версию компаньона на обоих ПК.";
  if (message.startsWith("Enter your friend")) return "Проверьте код друга. После переустановки Windows код может измениться.";
  if (message.startsWith("Another SR2 bridge")) return "Уже запущен другой сетевой мост. Закройте второй компаньон и повторите попытку.";
  if (message.startsWith("EOS listener unavailable")) return "Не удаётся принимать подключения EOS. Проверьте сеть и повторите попытку.";
  if (message.startsWith("Virtual adapter") || message.startsWith("Adapter ")) return "Ошибка адаптера. Проверьте wintun.dll и права администратора. " + message;
  if (message.startsWith("EOS authentication timed out")) return "Время входа в EOS истекло. Проверьте интернет и настройки eos.ini.";
  if (message.startsWith("EOS Connect login") || message.startsWith("Create product") || message.startsWith("Create device"))
    return "Не удалось войти в EOS. Проверьте интернет и настройки eos.ini. " + message;
  return message || "Сетевой мост завершился. Проверьте комплект файлов и повторите попытку.";
}

function App() {
  const [status, setStatus] = useState(initial);
  const [friend, setFriend] = useState("");
  const [settings, setSettings] = useState(false);
  const [error, setError] = useState("");
  const action = useRef(0);
  const [pollError, setPollError] = useState("");
  const [pending, setPending] = useState(false);
  const [copied, setCopied] = useState(false);
  const [wait, setWait] = useState(0);
  const busy = ["login","waiting","connected","stopping"].includes(status.phase);
  const active = busy;
  const valid = /^[0-9a-f]{32}$/i.test(friend.trim()) && friend.trim().toLowerCase() !== status.code.toLowerCase();

  useEffect(() => {
    let alive = true;
    let timer: ReturnType<typeof setTimeout>;
    let first = true;
    async function refresh() {
      // Odd generations belong to an action. Discard any older in-flight snapshots.
      const generation = action.current;
      try {
        if (generation % 2 === 0) {
          const next = await invoke<Status>("snapshot");
          if (alive && action.current === generation) {
            setPollError("");
            const autoLogin = first && next.configured && next.phase === "idle" && !next.code;
            first = false;
            setStatus(next);
            if (autoLogin) await act("start", {role:"id", friend:""});
          }
        }
      } catch (e) {
        if (alive && action.current === generation) setPollError(String(e));
      }
      if (alive) timer = setTimeout(refresh, 300);
    }
    void refresh();
    return () => { alive = false; clearTimeout(timer); };
  }, []);

  const loaded = Boolean(status.phase);
  useEffect(() => {
    if (!loaded) return;
    const frame = requestAnimationFrame(() => {
      if (document.querySelector(".content button")) {
        void invoke("screen_ready", {configured: status.configured}).catch(() => {});
      }
    });
    return () => cancelAnimationFrame(frame);
  }, [loaded, status.configured]);

  useEffect(() => {
    setWait(0);
    if (status.phase !== "waiting") return;
    const began = Date.now();
    const timer = setInterval(() => setWait(Math.floor((Date.now() - began) / 1000)), 1000);
    return () => clearInterval(timer);
  }, [status.phase]);

  async function act(command: string, args?: Record<string, string>) {
    if (action.current % 2) return;
    action.current++;
    setPending(true);
    setError("");
    try {
      await invoke(command, args);
      try {
        setStatus(await invoke("snapshot"));
        setPollError("");
      } catch (e) { setPollError(String(e)); }
    } catch (e) { setError(String(e)); }
    finally { action.current++; setPending(false); }
  }

  useEffect(() => { setCopied(false); }, [status.code]);

  const heading = active
    ? ({connected:"Связь установлена", stopping:"Отключаемся", login:"Вход в Epic Online Services"}[status.phase] ?? "Ожидаем друга")
    : "Играть с другом";
  const introduction = active
    ? status.phase === "connected"
      ? status.mode === "host" ? "Создайте кампанию по локальной сети в игре." : "Выберите кампанию друга в списке локальных игр."
      : status.phase === "login" ? "Проверяем настройки и получаем код игрока."
      : status.phase === "stopping" ? "Завершаем работу сетевого моста."
      : "Другу нужно ввести ваш код и выбрать вторую роль."
    : !status.phase ? "Загружаем настройки…" : status.configured
      ? "Обменяйтесь кодами и выберите, кто создаёт игру."
      : "Загрузите настройки, чтобы получить код игрока.";

  return <main className="shell">
    <header className="topbar">
      <div className="brand"><img src="/favicon.png" alt="" width="34" height="34"/><strong>Компаньон</strong></div>
      <button className="quiet settings-button" aria-expanded={settings} aria-controls="settings" disabled={!loaded || busy || pending} onClick={() => setSettings(!settings)}>Параметры</button>
    </header>
    {settings && <div id="settings" className="settings panel">
      <span>Настройки Epic Online Services</span><button className="quiet" disabled={busy || pending} onClick={() => void act("import_settings")}>Загрузить eos.ini</button>
    </div>}
    <section className="workspace">
      <div key={heading} className="heading">
        {active && <span aria-hidden="true" className={status.phase === "connected" ? "signal ready" : "signal searching"}/>}
        <h1>{heading}</h1>
        <p>{introduction}</p>
      </div>
      <section key={active ? "link" : status.configured ? "codes" : "setup"} className="panel content" aria-label="Совместная игра">
      {!status.phase ? <div className="loading" role="status" aria-label="Загрузка"/> : active ? <div className="space-y-4">
        <p aria-live="polite">{status.phase === "connected" ? (status.route === "direct" ? "Прямое соединение" : status.route === "relay" ? "Через сервер Epic" : "Соединение активно") : status.phase === "waiting" && wait >= 25 ? "Проверьте, что у друга запущен компаньон и оба ввели код друг друга. Повторяем подключение автоматически."  : status.detail || (status.phase === "stopping" ? "Закрываем соединение…" : status.phase === "login" ? "Входим в EOS…" : "Устанавливаем соединение…")}</p>
        <button className="quiet" onClick={() => void act("stop")} disabled={pending || status.phase === "stopping"}>{status.mode === "id" ? "Отмена" : "Отключиться"}</button>
      </div> : !status.configured ? <div className="space-y-4">
        <p>Выберите файл eos.ini из вашей рабочей папки компаньона.</p>
        <button className="primary" disabled={pending} onClick={() => void act("import_settings")}>Выбрать файл</button>
      </div> : <div className="space-y-4">
        <div><label htmlFor="mine">Ваш код</label><div className="flex gap-2"><input id="mine" value={status.code} readOnly placeholder={busy ? "Получаем код…" : "—"}/>
          <button className="quiet" disabled={pending || (!status.code && busy)} onClick={async () => {
            if (!status.code) { await act("start",{role:"id",friend:""}); return; }
            try { await navigator.clipboard.writeText(status.code); setCopied(true); setTimeout(() => setCopied(false), 1800); }
            catch { document.querySelector<HTMLInputElement>("#mine")?.select(); setError("Скопируйте выделенный код через Ctrl+C."); }
          }}>{status.code ? copied ? "Скопировано" : "Копировать" : "Получить"}</button></div></div>
        <div><label htmlFor="friend">Код друга</label><input id="friend" autoComplete="off" spellCheck={false} value={friend} maxLength={64} onChange={event => setFriend(event.target.value)} placeholder="Вставьте код друга"/>
          {friend.trim() && !valid && <p className="validation">{friend.trim().toLowerCase() === status.code.toLowerCase() ? "Это ваш код. Вставьте код друга." : "Код состоит из 32 символов, от 0 до 9 и от A до F."}</p>}</div>
        <div className="actions">
          {(["host","join"] as const).map(value => <button key={value} className={value === "host" ? "primary" : "quiet"} disabled={busy || pending || !valid || !status.code} onClick={() => {void act("start",{role:value, friend:friend.trim()});}}>{value === "host" ? "Создать кампанию" : "Присоединиться"}</button>)}
        </div>
      </div>}
      {(pollError || error || status.phase === "error") && <p role="alert" className="validation error">{pollError || error || bridgeError(status.detail)}</p>}
      </section>
    </section>
  </main>;
}

createRoot(document.getElementById("root")!).render(<App/>);
