import assert from 'node:assert/strict';
import test from 'node:test';
import { shownNumber } from '../src/utils/numberInput.js';

// Types a text key by key, as the field does: after every key the value goes to the page and comes back.
function type(text, normalize = value => value) {
  let shown = '';
  for (const key of text) {
    const typed = shown + key;
    // Not a number yet: the field reports nothing and is left alone.
    shown = typed.endsWith('.') ? typed : shownNumber(typed, normalize(Number.parseFloat(typed)));
  }
  return shown;
}

test('a typed decimal stays what was typed', () => {
  for (const text of ['38.5', '0.5', '2.05', '10.0', '7']) assert.equal(type(text), text);
  assert.equal(
    type('0.05', value => value || 0),
    '0.05',
  );
});

test('a value changed elsewhere replaces the typed text', () => {
  assert.equal(shownNumber('38.5', 40), '40');
});

test('an emptied field stays empty', () => {
  assert.equal(shownNumber('', NaN), '');
  assert.equal(shownNumber('', 0), ''); // the page turns no weight into 0
});

test('an untouched field shows the value', () => {
  assert.equal(shownNumber(null, 0), '0');
  assert.equal(shownNumber(null, 38.5), '38.5');
  assert.equal(shownNumber(null, undefined), '');
});
