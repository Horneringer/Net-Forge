import http from 'k6/http';
import { check } from 'k6';

export const options = {
  vus: 10,
  duration: '30s',
  insecureSkipTLSVerify: true,
  thresholds: {
    http_req_failed: ['rate<0.01'],
    checks: ['rate>0.99']
  }
};

const BASE_URL = 'https://127.0.0.1:5000';

export default function () {
  // Уникальный nickname, иначе 409 при повторном логине
  const nickname = `user_${__VU}_${__ITER}`;

  // 1) Логин — POST /api/login, тело {"nickname": "..."}
  const loginRes = http.post(
    `${BASE_URL}/api/login`,
    JSON.stringify({ nickname }),
    { headers: { 'Content-Type': 'application/json' } }
  );
  check(loginRes, { 'login 201': (r) => r.status === 201 });
  let session_id;
  try {
    const body = loginRes.json();
    session_id = body.session_id;
  } catch (e) {
    return;
  }
  if (!session_id) return;

  // 2) GET /ping (без сессии)
  const pingRes = http.get(`${BASE_URL}/ping`);
  check(pingRes, { 'ping 200': (r) => r.status === 200 });

  // 3) POST /api/messages с session_id и text
  const msgRes = http.post(
    `${BASE_URL}/api/messages`,
    JSON.stringify({ session_id, text: 'test message' }),
    { headers: { 'Content-Type': 'application/json' } }
  );
  check(msgRes, { 'message 201': (r) => r.status === 201 });

  // 4) Чтение истории — GET /api/messages?since_id=0
  const listRes = http.get(`${BASE_URL}/api/messages?since_id=0`);
  check(listRes, { 'messages 200': (r) => r.status === 200 });
}