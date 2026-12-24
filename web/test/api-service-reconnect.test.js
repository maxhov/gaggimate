import './support.js';
import assert from 'node:assert/strict';
import test, { beforeEach, mock } from 'node:test';

class FakeWebSocket {
  static OPEN = 1;
  static instances = [];
  listeners = {};
  readyState = 0;
  constructor(url) {
    this.url = url;
    FakeWebSocket.instances.push(this);
  }
  addEventListener(type, listener) {
    (this.listeners[type] ??= []).push(listener);
  }
  // Like the browser, close() only queues the close event; the test delivers it with fire().
  close() {
    this.readyState = 3;
  }
  fire(type, event = {}) {
    if (type === 'open') this.readyState = FakeWebSocket.OPEN;
    for (const listener of this.listeners[type] ?? []) listener(event);
  }
}
globalThis.WebSocket = FakeWebSocket;
globalThis.window = { location: { protocol: 'http:', host: 'localhost' } };

const {
  default: ApiService,
  createMachineState,
  getCachedSettings,
  invalidateSettingsCache,
  updateSettingsCache,
} = await import('../src/services/ApiService.js');

let api;
beforeEach(() => {
  mock.timers.reset();
  mock.timers.enable({ apis: ['setTimeout'] });
  mock.method(console, 'log', () => {});
  FakeWebSocket.instances = [];
  api = new ApiService({ socketUrl: 'ws://machine/ws', state: createMachineState() });
});

const sockets = () => FakeWebSocket.instances;
const connected = () => api.state.value.connected;

test('a close queued before a background suspend does not start a reconnect loop on resume', () => {
  api.connect();
  sockets()[0].fire('open');
  api.close();
  assert.equal(connected(), false);

  api.reopen();
  sockets()[1].fire('open');
  sockets()[0].fire('close');

  assert.equal(connected(), true);
  mock.timers.tick(60_000);
  assert.equal(sockets().length, 2, 'no further sockets were opened');
});

test('a replaced socket closing late leaves the new connection alone', () => {
  api.connect();
  sockets()[0].fire('open');
  api.connect();
  sockets()[1].fire('open');
  sockets()[0].fire('close');

  assert.equal(connected(), true);
  mock.timers.tick(60_000);
  assert.equal(sockets().length, 2);
});

test('stale messages and errors from a replaced socket are ignored', () => {
  api.connect();
  api.connect();
  sockets()[1].fire('open');
  sockets()[0].fire('error');
  assert.equal(sockets()[1].readyState, FakeWebSocket.OPEN, 'the current socket was not closed');
});

test('losing the current connection still reconnects with backoff', () => {
  api.connect();
  sockets()[0].fire('open');
  sockets()[0].fire('close');
  assert.equal(connected(), false);

  mock.timers.tick(999);
  assert.equal(sockets().length, 1);
  mock.timers.tick(1);
  assert.equal(sockets().length, 2);

  sockets()[1].fire('close');
  mock.timers.tick(1_999);
  assert.equal(sockets().length, 2, 'second attempt waits 2 s');
  mock.timers.tick(1);
  assert.equal(sockets().length, 3);
});

test('close() marks the machine disconnected and schedules nothing', () => {
  api.connect();
  sockets()[0].fire('open');
  api.close();
  sockets()[0].fire('close');

  assert.equal(connected(), false);
  mock.timers.tick(60_000);
  assert.equal(sockets().length, 1);
});

test('a machine that went silent is reconnected', () => {
  const status = { data: JSON.stringify({ tp: 'evt:status', ct: 93 }) };
  api.connect();
  sockets()[0].fire('open');
  for (let second = 0; second < 30; second++) {
    sockets()[0].fire('message', status);
    mock.timers.tick(1_000);
  }
  assert.equal(sockets().length, 1, 'a machine that keeps talking stays connected');

  sockets()[0].fire('message', { data: JSON.stringify({ tp: 'evt:ota-progress' }) });
  mock.timers.tick(59_000);
  assert.equal(sockets().length, 1, 'an update may stall for a while');

  sockets()[0].fire('message', status);
  mock.timers.tick(20_000);
  assert.equal(connected(), false);
  mock.timers.tick(1_000);
  assert.equal(sockets().length, 2);
  sockets()[1].fire('open');
  assert.equal(connected(), true);

  sockets()[1].fire('message', status);
  api.close();
  mock.timers.tick(60_000);
  assert.equal(sockets().length, 2, 'nothing is watched after close()');
});

// The settings cache lives in the same module, so its tests share the stubs above.
const autotuneResult = {
  data: JSON.stringify({ tp: 'evt:autotune-result', pid: '30.056,0.334,138.830,0.735' }),
};
const oldSettings = { pid: '58.397,1.027,249.055,0', targetSteamTemp: 150 };

test('an autotune result reaches the cached settings of the shown machine', () => {
  updateSettingsCache(oldSettings);
  new ApiService()._onMessage(autotuneResult);

  assert.deepEqual(getCachedSettings(), {
    pid: '30.056,0.334,138.830,0.735',
    targetSteamTemp: 150,
  });
});

test("another machine's autotune result leaves the cached settings alone", () => {
  updateSettingsCache(oldSettings);
  api._onMessage(autotuneResult);

  assert.equal(getCachedSettings(), oldSettings);
});

test('an autotune result does not make up a settings cache', () => {
  invalidateSettingsCache();
  new ApiService()._onMessage(autotuneResult);

  assert.equal(getCachedSettings(), null);
});
