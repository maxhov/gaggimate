import './support.js';
import assert from 'node:assert/strict';
import test from 'node:test';

const { newProfileId, saveProfile } = await import('../src/pages/ProfileEdit/saveProfile.js');

// Stores profiles like the machine does, and can lose the reply to a save.
function fakeMachine() {
  const stored = new Map();
  const favorites = [];
  const machine = { stored, favorites, losesReply: false };
  machine.request = async ({ tp, profile, id }) => {
    if (tp === 'req:profiles:favorite') {
      favorites.push(id);
      return {};
    }
    const saved = { ...profile, id: profile.id || `machine-${stored.size}` };
    stored.set(saved.id, saved);
    if (machine.losesReply) throw new Error('Request timed out');
    return { profile: saved };
  };
  return machine;
}

test('saving a new profile again after a lost reply does not make a second one', async () => {
  const machine = fakeMachine();
  const newId = newProfileId();
  machine.losesReply = true;
  await assert.rejects(saveProfile(machine, { label: 'Mine' }, newId));
  machine.losesReply = false;
  const saved = await saveProfile(machine, { label: 'Mine, changed' }, newId);
  assert.deepEqual([...machine.stored.values()], [saved]);
  assert.equal(saved.label, 'Mine, changed');
  assert.deepEqual(machine.favorites, [newId]);
});

test('an existing profile keeps its id and is not made a favorite', async () => {
  const machine = fakeMachine();
  const saved = await saveProfile(machine, { id: 'old', label: 'Mine' }, newProfileId());
  assert.equal(saved.id, 'old');
  assert.deepEqual(machine.favorites, []);
});

test('a refusal by the machine is an error', async () => {
  const machine = { request: async () => ({ error: 'Invalid profile' }) };
  await assert.rejects(saveProfile(machine, { id: 'old' }, null), /Invalid profile/);
});

test('a full list of favorites does not make the save fail', async () => {
  const machine = fakeMachine();
  const { request } = machine;
  machine.request = async message =>
    message.tp === 'req:profiles:favorite' ? { error: 'Favorite limit reached' } : request(message);
  assert.equal((await saveProfile(machine, { label: 'Mine' }, 'abc')).id, 'abc');
});

test('new ids are short enough for the shot log and differ', () => {
  assert.match(newProfileId(), /^[0-9a-f]{10}$/);
  assert.notEqual(newProfileId(), newProfileId());
});
