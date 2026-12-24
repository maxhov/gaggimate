import './support.js';
import assert from 'node:assert/strict';
import test from 'node:test';

const { aggregateTrendsByGranularity } = await import(
  '../src/pages/Statistics/utils/trendBuckets.js'
);

test('a shot made before the clock was set does not stretch the chart back to 1970', () => {
  const trends = [
    { timestamp: 640, duration: 28 },
    { timestamp: 1787000000, duration: 28 },
    { timestamp: 1787090000, duration: 30 },
  ];
  const points = aggregateTrendsByGranularity(trends, 'duration', 'day');
  assert.deepEqual(
    points.map(point => new Date(point.x).getFullYear()),
    [2026, 2026],
  );
});
