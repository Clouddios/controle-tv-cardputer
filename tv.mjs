// Uso: node tv.mjs KEY_VOLUP [KEY_ENTER ...]
import fs from 'node:fs';
process.env.NODE_TLS_REJECT_UNAUTHORIZED = '0';
const IP = '192.168.1.106';
const TOKEN_FILE = new URL('./token.txt', import.meta.url);
const token = fs.existsSync(TOKEN_FILE) ? fs.readFileSync(TOKEN_FILE, 'utf8').trim() : '';
const name = Buffer.from('Mac Claudio').toString('base64');
const url = `wss://${IP}:8002/api/v2/channels/samsung.remote.control?name=${name}` + (token ? `&token=${token}` : '');
const keys = process.argv.slice(2);
const ws = new WebSocket(url);
const t = setTimeout(() => { console.log('timeout (TV pode estar esperando "Permitir")'); process.exit(1); }, 180000);
ws.onmessage = async (ev) => {
  const msg = JSON.parse(ev.data);
  console.log('TV:', msg.event);
  if (msg.event === 'ms.channel.connect') {
    if (msg.data?.token) { fs.writeFileSync(TOKEN_FILE, msg.data.token); console.log('token salvo'); }
    for (const k of keys) {
      ws.send(JSON.stringify({ method: 'ms.remote.control', params: { Cmd: 'Click', DataOfCmd: k, Option: 'false', TypeOfRemote: 'SendRemoteKey' } }));
      console.log('enviado', k);
      await new Promise(r => setTimeout(r, 400));
    }
    clearTimeout(t); setTimeout(() => process.exit(0), 300);
  } else if (msg.event === 'ms.channel.unauthorized') { console.log('NEGADO pela TV'); process.exit(2); }
};
ws.onerror = (e) => { console.log('erro', e.message ?? e); };
