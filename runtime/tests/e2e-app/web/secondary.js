// Listener-only until `ping` arrives from main (proves LNG_EV_WEBVIEW_COMMITTED tracked generation).
let answered = false;
window.__long.listen((raw) => {
  if (answered) return;
  const msg = JSON.parse(raw);
  if (msg.event === 'ping' && msg.payload && msg.payload.from === 'main') {
    answered = true;
    window.__long.invoke('win.pong', { token: msg.payload.token }).catch(() => {});
  }
});
