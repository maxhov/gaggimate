import assert from 'node:assert/strict';
import { registerHooks } from 'node:module';
import test from 'node:test';

registerHooks({
  resolve(specifier, context, next) {
    if (specifier === '@lingui/core/macro')
      return { url: 'data:text/javascript,export const t = String.raw;', shortCircuit: true };
    return next(specifier, context);
  },
});

const { computeStatistics } = await import('../src/pages/Statistics/services/StatisticsService.js');

// A shot as the analyzer returns it; without a scale every recorded weight is 0.
function shot(recorded, listed) {
  const w = { avg: recorded / 2, min: 0, max: recorded };
  const profilePhase = { targets: [{ type: 'volumetric', value: 36 }] };
  const phase = { number: 0, name: 'Brew', duration: 28, water: 60, weight: recorded };
  return {
    analysis: {
      total: { duration: 28, water: 60, weight: recorded, w },
      phases: [{ ...phase, profilePhase, stats: { w } }],
    },
    meta: { id: 1, timestamp: 1, profileName: '9 Bar', weight: listed },
  };
}

test('a shot without a scale counts with the weight from its notes', () => {
  const result = computeStatistics([shot(0, 37), shot(35, 35)]);
  assert.equal(result.summary.totalWeight, 72);
  assert.equal(result.metrics.w.min, 35);
  assert.equal(result.profileGroups[0].avgWeight, 36);
  assert.deepEqual(
    result.trends.map(trend => trend.weight),
    [37, 35],
  );
});

test('a shot without any weight is left out of the weight figures', () => {
  const result = computeStatistics([shot(0, null), shot(35, 35)]);
  assert.equal(result.summary.avgWeight, 35);
  assert.equal(result.metrics.w.avg, 35);
  assert.equal(result.metrics.w.count, 1);
  assert.equal(result.profileGroups[0].avgWeight, 35);
  assert.equal(result.phaseStats[0].metrics.w.count, 1);
  assert.equal(result.phaseStats[0].targetDeltas.w.actual, 35);
  assert.equal(result.trends[0].weight, undefined);
});

test('no weights at all is not shown as 0 g', () => {
  const result = computeStatistics([shot(0, null)]);
  assert.equal(result.metrics.w.avg, null);
  assert.equal(result.profileGroups[0].avgWeight, null);
  assert.equal(result.phaseStats[0].metrics.w.avg, null);
  assert.equal(result.phaseStats[0].targetDeltas.w, undefined);
});
