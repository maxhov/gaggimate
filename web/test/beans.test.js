import './support.js';
import assert from 'node:assert/strict';
import test from 'node:test';

const {
  describeChange,
  findMistake,
  findRecipe,
  grindOf,
  isSettled,
  newBag,
  suggestProfile,
  withProfile,
} = await import('../src/pages/Beans/recipes.js');
const { askBeans, beansState } = await import('../src/services/beans.js');
const { machine } = await import('../src/services/ApiService.js');

const PROFILES = [
  { id: 'flush', label: 'Flush', utility: true },
  { id: 'descale', label: 'LM Leva descale' },
  { id: 'a', label: '9 bar' },
  { id: 'b', label: 'LM Leva' },
  { id: 'c', label: "Damian's LM Leva 92 °C" },
  { id: 'd', label: 'Adaptive v3', selected: true },
  { id: 'e', label: 'Cremina lever' },
];

test('each roast gets the profile that suits it', () => {
  assert.equal(suggestProfile(PROFILES, 'light').id, 'd');
  assert.equal(suggestProfile(PROFILES, 'medium').id, 'c');
  assert.equal(suggestProfile(PROFILES, 'dark').id, 'e');
});

test('without a known profile the one in use is suggested, never a cleaning profile', () => {
  const others = [
    { id: 'flush', label: 'Flush', selected: true },
    { id: 'x', label: 'Mine' },
    { id: 'y', label: 'Other', selected: true },
  ];
  assert.equal(suggestProfile(others, 'dark').id, 'y');
  assert.equal(suggestProfile([others[0]], 'dark'), undefined);
  assert.equal(findMistake({ ...newBag([]), name: 'Peru' }), 'profile');
});

test('a new bag only needs a name', () => {
  const bag = newBag(PROFILES);
  assert.equal(findMistake(bag), 'name');
  assert.equal(findMistake({ ...bag, name: 'Peru' }), null);
});

test('missing and impossible numbers are found', () => {
  const bag = { ...newBag(PROFILES), name: 'Peru' };
  const withDrink = values => ({
    ...bag,
    drinks: [bag.drinks[0], { ...bag.drinks[1], ...values }],
  });
  assert.equal(findMistake(withDrink({ dose: NaN })), 'dose');
  assert.equal(findMistake(withDrink({ yield: 0 })), 'yield');
  assert.equal(findMistake(withDrink({ temperature: NaN })), 'temperature');
  assert.equal(findMistake(withDrink({ temperature: 40 })), 'temperature');
  assert.equal(findMistake(withDrink({ name: ' ' })), 'drink');
  assert.equal(findMistake({ ...bag, grind: -1 }), 'grind');
});

test('a recipe is settled as long as it is the one that was good', () => {
  assert.equal(isSettled({ rev: 3, settled: 3 }), true);
  assert.equal(isSettled({ rev: 4, settled: 3 }), false);
  assert.equal(isSettled({ rev: 0, settled: 0 }), false);
  assert.equal(isSettled({ rev: 3 }), false); // older firmware
});

test('a drink uses the grind of the bag unless it has its own', () => {
  assert.equal(grindOf({ grind: 4.6 }, { grind: 0 }), 4.6);
  assert.equal(grindOf({ grind: 4.6 }, { grind: 5 }), 5);
});

test('a change is shown in the numbers on the machine', () => {
  const values = { temperature: 0, yield: 36, grind: 4.6 };
  const change = (step, after) => ({ step, before: values, after: { ...values, ...after } });
  assert.deepEqual(describeChange(change('less', { yield: 33 }), 92), {
    kind: 'yield',
    step: 'less',
    from: '36 g',
    to: '33 g',
  });
  assert.deepEqual(describeChange(change('warmer', { temperature: 1 }), 92), {
    kind: 'temperature',
    step: 'warmer',
    from: '92 °C',
    to: '93 °C',
  });
  assert.equal(describeChange(change('finer', { grind: 4.4000001 }), 92).to, '4.4');
});

test('a change without a known grind setting only has a direction', () => {
  const values = { temperature: 0, yield: 36, grind: 0 };
  assert.deepEqual(describeChange({ step: 'finer', before: values, after: values }, 92), {
    kind: 'grind',
    step: 'finer',
  });
});

test('the recipe in use is gone together with its bag or drink', () => {
  const state = { beans: [{ id: 'peru', drinks: [{ id: 'espresso' }] }] };
  assert.equal(findRecipe(state, { bean: 'peru', drink: 'espresso' }).bean.id, 'peru');
  assert.equal(findRecipe(state, { bean: 'peru', drink: 'latte' }), null);
  assert.equal(findRecipe(state, { bean: 'other', drink: 'espresso' }), null);
  assert.equal(findRecipe(state, null), null);
  assert.equal(findRecipe(null, null), null);
});

test('another profile starts without what was adjusted for the one before', () => {
  const drink = { id: 'espresso', profileId: 'a', temperature: 2, dose: 18, yield: 36, time: 10 };
  assert.deepEqual(
    { ...drink, ...withProfile('b') },
    { id: 'espresso', profileId: 'b', temperature: 0, dose: 18, yield: 36, time: 0 },
  );
});

test('a refusal still shows the newest beans', async () => {
  const last = { bean: 'peru', drink: 'espresso' };
  const answer = {
    version: 7,
    beans: [],
    active: null,
    last,
    pending: null,
    askReviews: true,
    grinder: { step: 1 },
  };
  const api = { request: async () => ({ ...answer, error: 'Changed in the meantime' }) };
  await assert.rejects(askBeans(api, 'save', { beans: {} }), /Changed in the meantime/);
  assert.deepEqual(beansState.value, answer);
});

test('after a lost connection the beans count as old on every page', () => {
  machine.value = { ...machine.value, connected: true };
  beansState.value = { version: 1, beans: [], active: null, pending: null, grinder: { step: 1 } };
  machine.value = { ...machine.value, connected: false };
  machine.value = { ...machine.value, connected: true };
  assert.equal(beansState.value.version, null); // the number starts over when the machine restarts
});
