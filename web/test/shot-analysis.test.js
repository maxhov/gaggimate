import './support.js';
import assert from 'node:assert/strict';
import test from 'node:test';

const { calculateShotMetrics } = await import(
  '../src/pages/ShotAnalyzer/services/analyzer/shotAnalysis.js'
);
const { getAnalysisTableResults } = await import(
  '../src/pages/ShotAnalyzer/components/analysisTable/analysisTablePhases.js'
);
const { buildPhaseAnnotations, buildPhaseOverviewRows } = await import(
  '../src/pages/ShotAnalyzer/components/shotChart/model/phaseAnnotations.js'
);
const { resolveProfilePhaseIndices } = await import(
  '../src/pages/ShotAnalyzer/services/analyzer/profilePhases.js'
);
const { getKnownWeight } = await import('../src/pages/ShotAnalyzer/utils/analyzerUtils.js');

const settings = { scaleDelayMs: 200, sensorDelayMs: 200, isAutoAdjusted: false };

// 1 sample per second. After the stop the pump is off, but the scale still sees the last drips.
function shot({ phaseNames = ['Brew'], phaseSeconds = 10, tail = 0 }) {
  const samples = [];
  const add = (phaseNumber, values, extendedRecording) =>
    samples.push({
      t: samples.length * 1000,
      phaseNumber,
      ct: 93,
      tt: 93,
      tp: 9,
      tf: 0,
      vf: 0,
      ...values,
      systemInfo: { extendedRecording, bluetoothScaleConnected: true, activeScaleConnected: true },
    });
  const phaseTransitions = phaseNames.map((phaseName, phaseNumber) => {
    const sampleIndex = samples.length;
    for (let i = 0; i < phaseSeconds; i++)
      add(phaseNumber, { cp: 9, fl: 2, pf: 2, v: samples.length }, false);
    return { sampleIndex, phaseNumber, phaseName };
  });
  for (let i = 0; i < tail; i++)
    add(phaseNames.length - 1, { cp: 0, fl: 0, pf: 0, v: samples.length }, true);
  return { id: '1', sampleInterval: 1000, samples, phaseTransitions };
}

test('the last drips after the stop do not lower the averages', () => {
  const { total } = calculateShotMetrics(shot({ tail: 5 }), null, settings);
  assert.equal(total.p.avg, 9);
  assert.equal(total.f.avg, 2);
  assert.equal(total.weight, 14); // the drips do count for the weight
});

test('the last phase ends when the pump stops', () => {
  const { phases } = calculateShotMetrics(shot({ tail: 5 }), null, settings);
  assert.equal(phases[0].duration, 10);
  assert.equal(phases[0].stats.p.avg, 9);
  assert.equal(phases[0].weight, 14);
});

test('the table still shows the whole recording in its extended total', () => {
  const table = getAnalysisTableResults(calculateShotMetrics(shot({ tail: 5 }), null, settings));
  assert.equal(table.total.p.avg, 9);
  assert.equal(table.extendedTotal.duration, 14);
  assert.ok(table.extendedTotal.p.avg < 9);
});

test('phases with the same name keep their own number and stop reason', () => {
  const data = shot({ phaseNames: ['Pump', 'Bloom', 'Pump', 'End'] });
  const profile = {
    phases: ['Pump', 'Bloom', 'Pump', 'End'].map(name => ({ name, duration: 10, targets: [] })),
  };
  const results = calculateShotMetrics(data, profile, settings);
  assert.deepEqual(
    buildPhaseOverviewRows({ shotData: data, results }).map(row => row.phaseNumber),
    [1, 2, 3, 4],
  );

  results.phases[0].exit = { reason: 'Pumped Water Stop', type: 'pumped' };
  results.phases[2].exit = { reason: 'Pressure Stop', type: 'pressure' };
  const annotations = buildPhaseAnnotations({
    shotData: data,
    results,
    samples: data.samples,
    maxTime: 39,
    colors: {},
    visibility: {},
    usePhaseNumbers: true,
  });
  assert.deepEqual(annotations.phase_stop_3.content, ['3']);
  assert.equal(annotations.phase_stop_3.yValue, 9); // the pressure, not the flow of phase 1
});

test('a phase name the machine cut off still finds its phase in the profile', () => {
  const name = 'Pressure ramp until first drops';
  const phases = [{ name: 'Fill' }, { name }];
  const recorded = new Map([
    [0, 'Fill'],
    [1, name.slice(0, 24)],
  ]);
  assert.equal(resolveProfilePhaseIndices([0, 1], recorded, { phases }).get(1), 1);
});

test('the shown weight is the one from the notes, then the scale, and never a made-up 0', () => {
  assert.equal(getKnownWeight({ weight: 0, w: { max: 0 } }, { doseOut: '45.8' }), 45.8);
  assert.equal(getKnownWeight({ weight: 36, w: { max: 36 } }, { doseOut: '' }), 36);
  assert.equal(getKnownWeight({ weight: 0, w: { max: 0 } }, {}), undefined);
  assert.equal(getKnownWeight(undefined, undefined), undefined);
});
