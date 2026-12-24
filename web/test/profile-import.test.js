import './support.js';
import assert from 'node:assert/strict';
import test from 'node:test';

const { parseProfile } = await import('../src/pages/ProfileList/utils.js');

const gaggiuino = phase =>
  parseProfile(
    JSON.stringify({
      name: 'Imported',
      waterTemperature: 93,
      phases: [
        { type: 'PRESSURE', target: { end: 9, time: 4000, curve: 'EASE_IN_OUT' }, ...phase },
      ],
    }),
  )[0].phases[0];

test('a Gaggiuino ramp keeps its curve', () => {
  assert.equal(gaggiuino({ stopConditions: { time: 20000 } }).transition.type, 'ease-in-out');
});

test('a Gaggiuino phase without a time limit is not skipped', () => {
  assert.equal(gaggiuino({ stopConditions: { time: 20000 } }).duration, 20);
  assert.equal(gaggiuino({ stopConditions: { weight: 36 } }).duration, 60);
  assert.equal(gaggiuino({}).duration, 4); // nothing but the ramp ends it
});

test('a file that is not a profile gives nothing', () => {
  assert.deepEqual(parseProfile('hello'), []);
});
