import http from 'k6/http';
import { check } from 'k6';
export const options = {
  vus: 10,
  duration: '30s',
  insecureSkipTLSVerify: true,
  thresholds: {
    http_req_duration: ['p(95)<100'],   // 95% запросов быстрее 100 ms
    http_req_failed: ['rate<0.01'],    // меньше 1% ошибок
    checks: ['rate>0.99']              // больше 99% проверок прошло
  }
};
export default function () {
  const res = http.get('https://127.0.0.1:5000/ping');
  check(res, {
    'status 200': (r) => r.status === 200,
    'response time < 50ms': (r) => r.timings.duration < 10
  });
}