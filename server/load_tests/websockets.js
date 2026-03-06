import ws from 'k6/ws';
import { check } from 'k6';

export const options = {
  vus: 50,
  duration: '100s',
  insecureSkipTLSVerify: true,
  thresholds: {
    http_req_failed: ['rate<0.01'],
    checks: ['rate>0.99']
  }
};

const WS_URL = 'wss://127.0.0.1:5000';

export default function () {
  const res = ws.connect(WS_URL, { insecureSkipTLSVerify: true }, function (socket) {
    let nickname_sent = false;

    socket.on('open', () => {
      //Первый фрейм — только nickname 
      socket.send(JSON.stringify({ nickname: `ws_${__VU}_${__ITER}` }));
      nickname_sent = true;
    });

    socket.on('message', (data) => {
      //Опционально: проверка, что сервер не вернул ошибку
      try {
        const msg = JSON.parse(data);
        if (msg.error) {
          // можно залогировать или пометить итерацию как failed
        }
      } catch (_) {}
    });

    //После nickname шлём сообщения в формате {"text": "..."}
    socket.send(JSON.stringify({ text: 'hello' }));
    socket.send(JSON.stringify({ text: 'test' }));

    socket.setTimeout(() => socket.close(), 2000);
  });

  check(res, { 'WS handshake 101': (r) => r && r.status === 101 });
}