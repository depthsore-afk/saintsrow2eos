import { setTimeout as sleep } from "node:timers/promises";

let last = "";
async function setupVisible(debuggerUrl) {
  const socket = new WebSocket(debuggerUrl);
  return new Promise((resolve, reject) => {
    const timeout = setTimeout(() => { socket.close(); resolve(false); }, 2000);
    socket.addEventListener("open", () => socket.send(JSON.stringify({
      id: 1, method: "Runtime.evaluate",
      params: {expression: 'document.body?.innerText || document.documentElement?.outerHTML.slice(0, 1000)'}
    })));
    socket.addEventListener("message", event => {
      clearTimeout(timeout);
      socket.close();
      last = JSON.parse(event.data).result?.result?.value || event.data;
      resolve(last.includes("Выбрать файл"));
    });
    socket.addEventListener("error", event => { clearTimeout(timeout); reject(event); });
  });
}

const deadline = Date.now() + 30000;
while (Date.now() < deadline) {
  try {
    const response = await fetch("http://127.0.0.1:9222/json/list", {signal: AbortSignal.timeout(1000)});
    const targets = await response.json();
    for (const target of targets) {
      if (target.type === "page" && await setupVisible(target.webSocketDebuggerUrl)) {
        console.log("Russian setup screen rendered and backend responded");
        process.exit(0);
      }
    }
  } catch (error) { if (!last) last = String(error); }
  await sleep(400);
}
throw new Error("Russian setup screen was not observable through WebView2: " + last);
