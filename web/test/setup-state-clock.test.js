import './support.js';
import assert from 'node:assert/strict';
import test from 'node:test';

const { checkSetup } = await import('../src/pages/SetupWizard/setupState.js');
const { clock24hSignal, setClock24h } = await import('../src/utils/dashboardManager.js');

async function startWith(settings) {
  globalThis.fetch = async () => new Response(JSON.stringify({ setupDone: true, ...settings }));
  await checkSetup({ fresh: true });
}

test('the clock format is known once the app has started, without opening the settings', async () => {
  await startWith({ clock24hFormat: true });
  assert.equal(clock24hSignal.value, true);
  await startWith({ clock24hFormat: false });
  assert.equal(clock24hSignal.value, false);
});

test('settings without a clock format leave it as it is', async () => {
  setClock24h(true);
  await startWith({});
  assert.equal(clock24hSignal.value, true);
});
