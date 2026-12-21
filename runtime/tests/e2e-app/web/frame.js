// A same-origin subframe calling long://ipc/ itself: Rattle refuses it as not the main frame.
const frame = 'same';
fetch('long://ipc/', { method: 'POST', body: JSON.stringify({ id: 'f1', cmd: 'greet', args: { name: 'frame' } }) })
  .then(async (response) => {
    let code = null;
    try { code = (await response.json()).error.code; } catch (e) { /* unreadable */ }
    parent.postMessage({ frame, status: response.status, code }, '*');
  })
  .catch((e) => parent.postMessage({ frame, status: 0, code: String(e) }, '*'));
