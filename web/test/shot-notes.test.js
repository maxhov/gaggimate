import './support.js';
import assert from 'node:assert/strict';
import test, { beforeEach } from 'node:test';

const { rebaseAnalyzerNotes } = await import(
  '../src/pages/ShotAnalyzer/services/analyzerNotesMerge.js'
);
const { notesService } = await import('../src/pages/ShotAnalyzer/services/NotesService.js');

// A machine that keeps notes; `fail` holds how the next requests go wrong.
let stored;
let fail;
beforeEach(() => {
  stored = { ...notesService.getDefaults('7'), beanType: 'Ethiopia' };
  fail = [];
  notesService.setApiService({
    async request({ tp, notes }) {
      const problem = fail.shift();
      if (problem === 'offline') throw new Error('offline');
      if (tp === 'req:history:notes:save') stored = notes;
      if (problem === 'no answer') throw new Error('timeout');
      return { notes: stored };
    },
  });
});

function openShot(baseline = { ...stored }) {
  return {
    baseline,
    initial: notesService.getDefaults('7'),
    notes: baseline || notesService.getDefaults('7'),
    blocked: false,
    dirtyFields: new Set(),
    autoFillFields: new Set(),
  };
}

function edit(session, values) {
  session.notes = { ...session.notes, ...values };
  Object.keys(values).forEach(field => session.dirtyFields.add(field));
  return notesService.saveAnalyzerMachineNotes('7', session.notes, session);
}

test('after a failed save the next edit saves both', async () => {
  const session = openShot();
  fail = ['offline'];
  await assert.rejects(edit(session, { doseIn: '17.6' }));
  await edit(session, { doseOut: '45.8' });
  assert.equal(stored.doseIn, '17.6');
  assert.equal(stored.doseOut, '45.8');
  assert.equal(stored.beanType, 'Ethiopia');
});

test('an edit made while a save is failing is not lost', async () => {
  const session = openShot();
  fail = ['offline'];
  const first = edit(session, { doseIn: '17.6' });
  const second = edit(session, { doseOut: '45.8' });
  await assert.rejects(first);
  await second;
  assert.equal(stored.doseIn, '17.6');
  assert.equal(stored.doseOut, '45.8');
});

test('a save whose answer got lost is not taken for a change by someone else', async () => {
  const session = openShot();
  fail = [null, 'no answer'];
  await assert.rejects(edit(session, { doseIn: '1' }));
  await edit(session, { doseIn: '17.6' });
  assert.equal(stored.doseIn, '17.6');
});

test('notes that could not be loaded are not overwritten by an edit', async () => {
  const session = openShot(null);
  await edit(session, { doseIn: '17.6' });
  assert.equal(stored.doseIn, '17.6');
  assert.equal(stored.beanType, 'Ethiopia');

  const other = openShot(null);
  await assert.rejects(edit(other, { beanType: 'Kenya' }), { notesConflict: true });
  assert.equal(stored.beanType, 'Ethiopia');
});

test('a real change by someone else still stops the autosave', async () => {
  const session = openShot();
  stored = { ...stored, beanType: 'Kenya' };
  await assert.rejects(edit(session, { beanType: 'Brazil' }), { notesConflict: true });
  await edit(session, { beanType: 'Peru' });
  assert.equal(stored.beanType, 'Kenya');
});

test('notes changed after an import win over the ones in the file', async () => {
  const file = { doseIn: '18', beanType: 'From the file' };
  assert.equal((await notesService.loadNotes('t', 'temp', file)).beanType, 'From the file');
  await notesService.saveNotes('t', 'temp', { ...file, beanType: 'Corrected' });
  assert.equal((await notesService.loadNotes('t', 'temp', file)).beanType, 'Corrected');
});

test('a rating from a page that was already open keeps the review from the display', () => {
  const opened = { ...stored, strength: '', bean: { id: 'peru', learned: false } };
  const reviewed = {
    ...opened,
    balanceTaste: 'sour',
    strength: 'weak',
    bean: { id: 'peru', learned: true },
  };
  assert.deepEqual(rebaseAnalyzerNotes(opened, { ...opened, rating: 4 }, reviewed), {
    ...reviewed,
    rating: 4,
  });
});
