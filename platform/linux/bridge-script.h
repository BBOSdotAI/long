/* The JS bridge, injected at document start into the top frame only. Envelope and reply shape:
 * docs/abi/long-platform.md "IPC transport". Ids are random, never a counter (RT#5). */
#ifndef LNG_BRIDGE_JS_H
#define LNG_BRIDGE_JS_H

static const char LNG_BRIDGE_JS[] =
    "(() => {\n"
    "  if (window.top !== window || window.__long) return;\n"
    "  const listeners = new Set();\n"
    "  const randomId = () => Array.from(crypto.getRandomValues(new Uint8Array(12)),\n"
    "    (b) => b.toString(16).padStart(2, '0')).join('');\n"
    "  async function invoke(cmd, args) {\n"
    "    const id = randomId();\n"
    "    const response = await fetch('long://ipc/', { method: 'POST', referrerPolicy: 'unsafe-url',\n"
    "      body: JSON.stringify({ id, cmd, args: args === undefined ? null : args }) });\n"
    "    if (!response.ok) throw new Error('long ipc: HTTP ' + response.status);\n"
    "    const reply = await response.json();\n"
    "    if (reply.id !== id) throw new Error('long ipc: reply id mismatch');\n"
    "    if (!reply.ok) {\n"
    "      const error = new Error((reply.error && reply.error.message) || 'command failed');\n"
    "      error.code = reply.error && reply.error.code;\n"
    "      throw error;\n"
    "    }\n"
    "    return reply.data;\n"
    "  }\n"
    "  function listen(callback) { listeners.add(callback); return () => listeners.delete(callback); }\n"
    "  function receive(message) {\n"
    "    for (const callback of listeners) { try { callback(message); } catch (e) { console.error(e); } }\n"
    "  }\n"
    "  Object.defineProperty(window, '__long', { value: Object.freeze({ invoke, listen }) });\n"
    "  Object.defineProperty(window, '__long_receive', { value: receive });\n"
    "})();\n";

#endif
