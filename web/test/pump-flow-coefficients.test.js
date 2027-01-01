import './support.js';
import assert from 'node:assert/strict';
import test from 'node:test';

const { parseCoeffs } = await import('../src/utils/pumpFlowCalibration.js');

test('the two-value pump model is read as the flows at 1 and 9 bar', () => {
  assert.deepEqual(parseCoeffs('10.2,8.5'), [10.2, 8.5]);
});

test('a polynomial pump model is refused before a run', () => {
  assert.throws(() => parseCoeffs('1,2,3,4'), /polynomial model/);
});

test('coefficients that are not numbers are refused', () => {
  assert.throws(() => parseCoeffs(''), /not numeric/);
  assert.throws(() => parseCoeffs('a,b'), /not numeric/);
});
