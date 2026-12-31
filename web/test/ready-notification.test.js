import assert from 'node:assert/strict';
import test from 'node:test';
import { i18n } from '@lingui/core';
import { createServer } from 'vite';

const status = (currentTemperature, warmupMinutes = 0, more = {}) => ({
  mode: 1,
  currentTemperature,
  targetTemperature: 93,
  warmupMinutes,
  ...more,
});

// The machine is ready when the boiler is at brew temperature, not when it passes it on the way to something hotter.
test('"Ready to brew" waits for the end of the warm-up boost and the flush after it', async () => {
  const vite = await createServer({
    logLevel: 'silent',
    server: { middlewareMode: true, ws: false },
    appType: 'custom',
  });
  i18n.activate('en');
  try {
    const { MachineMonitor } = await vite.ssrLoadModule('/src/app/notifications.js');
    const readyAt = frames => {
      const ready = [];
      const monitor = new MachineMonitor({}, { on: () => 1 }, e => ready.push(e.event));
      return frames.findIndex(frame => {
        monitor.check(frame);
        return ready.includes('preheated');
      });
    };
    assert.equal(readyAt([status(20), status(80), status(92.5), status(94)]), 2);
    const boosted = [
      status(20, 4),
      status(93, 4),
      status(108, 1),
      status(108),
      status(101),
      status(94),
    ];
    assert.equal(readyAt(boosted), 5);
    // The app was opened while the boiler was hot already, or the user went to the grinder in the meantime.
    const tooHot = status(107, 0, { tooHotFromWarmup: true });
    assert.equal(readyAt([status(108, 3), tooHot, status(107), status(95)]), 3);
    const grinding = status(108, 3, { mode: 4 });
    assert.equal(readyAt([status(20, 3), grinding, status(108, 1), tooHot, status(94)]), 4);
  } finally {
    await vite.close();
  }
});
