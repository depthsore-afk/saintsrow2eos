import { useEffect, useState } from "react";
import { createRoot } from "react-dom/client";
import { invoke } from "@tauri-apps/api/core";
import "./style.css";

type Status = {configured: boolean; code: string; phase: string; mode: string; detail: string; route: string};
const initial: Status = {configured:false,code:"",phase:"",mode:"",detail:"",route:""};

function App() {
  const [status, setStatus] = useState(initial);
  const [friend, setFriend] = useState("");
  const [role, setRole] = useState<"host"|"join">("host");
  const [settings, setSettings] = useState(false);
  const [error, setError] = useState("");
  const [pending, setPending] = useState(false);
  const [copied, setCopied] = useState(false);
  const [wait, setWait] = useState(0);
  const busy = ["login","waiting","connected","stopping"].includes(status.phase);
  const active = status.mode !== "id" && busy;
  const valid = /^[0-9a-f]{32}$/i.test(friend.trim()) && friend.trim().toLowerCase() !== status.code.toLowerCase();

  useEffect(() => {
    let alive = true;
    let timer: ReturnType<typeof setTimeout>;
    async function refresh() {
      try { const next = await invoke<Status>("snapshot"); if (alive) setStatus(next); }
      catch (e) { if (alive) setError(String(e)); }
      if (alive) timer = setTimeout(refresh, 300);
    }
    void invoke<Status>("snapshot").then(s => {
      if (alive && s.configured) return invoke("start",{role:"id", friend:""});
    }).catch(e => { if (alive) setError(String(e)); }).finally(() => { if (alive) void refresh(); });
    return () => { alive = false; clearTimeout(timer); };
  }, []);

  useEffect(() => {
    setWait(0);
    if (status.phase !== "waiting") return;
    const began = Date.now();
    const timer = setInterval(() => setWait(Math.floor((Date.now() - began) / 1000)), 1000);
    return () => clearInterval(timer);
  }, [status.phase]);

  async function act(command: string, args?: Record<string, string>) {
    setPending(true);
    setError("");
    try {
      await invoke(command, args);
      setStatus(await invoke("snapshot"));
    } catch (e) { setError(String(e)); }
    finally { setPending(false); }
  }

  return <main className="mx-auto max-w-[860px] px-6 py-7 sm:px-10">
    <header className="flex items-center justify-between gap-4 border-b border-white/10 pb-5">
      <div className="flex items-center gap-3"><span className="crest" aria-hidden="true">⚜</span><strong>Saints Row 2</strong></div>
      <button className="quiet" aria-expanded={settings} disabled={busy || pending} onClick={() => setSettings(!settings)}>Параметры</button>
    </header>
    {settings && <div className="mt-4 flex flex-wrap items-center justify-between gap-3 rounded-xl border border-white/10 p-4">
      <span>Настройки Epic Online Services</span><button className="quiet" disabled={busy || pending} onClick={() => void act("import_settings")}>Загрузить eos.ini</button>
    </div>}
    <section className="hero mt-6 rounded-2xl p-6 sm:p-8">
      <p className="text-sm font-bold text-amber-300">Совместная кампания</p>
      <h1 className="mt-2 text-3xl font-semibold sm:text-4xl">{active ? (status.phase === "connected" ? "Связь установлена" : status.phase === "stopping" ? "Отключаемся" : status.phase === "login" ? "Входим в Epic Online Services" : "Ожидаем друга") : "Играть с другом"}</h1>
      <p className="mt-3 max-w-lg text-violet-100/80">{active ? (
        status.phase === "connected" ? (role === "host" ? "Откройте Saints Row 2 и создайте кампанию по локальной сети." : "Откройте Saints Row 2 и выберите кампанию друга в списке локальных игр.")
        : "Другу нужно ввести ваш код и выбрать вторую роль."
      ) : "Обменяйтесь кодами, затем выберите, кто создаёт игру."}</p>
    </section>
    <section key={active ? "link" : "setup"} className="panel mt-4 rounded-2xl p-6 sm:p-7">
      {active ? <div className="space-y-4">
        <p aria-live="polite">{status.phase === "connected" ? (status.route === "direct" ? "Прямое соединение" : status.route === "relay" ? "Через сервер Epic" : "Соединение активно") : wait >= 25 ? "Проверьте, что у друга запущен компаньон и оба ввели код друг друга. Повторяем подключение автоматически." : status.detail || "Устанавливаем соединение…"}</p>
        <button className="quiet" onClick={() => void act("stop")} disabled={pending || status.phase === "stopping"}>Отключиться</button>
      </div> : !status.configured && status.phase !== "" ? <div className="space-y-4">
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
          {friend.trim() && !valid && <p className="mt-2 text-sm text-amber-200">{friend.trim().toLowerCase() === status.code.toLowerCase() ? "Это ваш код. Вставьте код друга." : "Код состоит из 32 символов, от 0 до 9 и от A до F."}</p>}</div>
        <div className="grid gap-2 sm:grid-cols-2">
          {(["host","join"] as const).map(value => <button key={value} className="primary" disabled={busy || pending || !valid || !status.code} onClick={() => {setRole(value); void act("start",{role:value, friend:friend.trim()});}}>{value === "host" ? "Создать кампанию" : "Присоединиться"}</button>)}
        </div>
      </div>}
      {(error || status.phase === "error") && <p role="alert" className="mt-4 break-words text-sm text-rose-200">{error || status.detail || "Сетевой мост завершился. Проверьте комплект файлов и повторите попытку."}</p>}
    </section>
  </main>;
}

createRoot(document.getElementById("root")!).render(<App/>);
