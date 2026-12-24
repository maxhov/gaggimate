import './support.js';
import assert from 'node:assert/strict';
import test from 'node:test';

// Just enough of a page for Preact to run a component that draws nothing.
class FakeNode {
  childNodes = [];
  get firstChild() {
    return this.childNodes[0];
  }
  insertBefore(child) {
    this.childNodes.push(child);
    child.parentNode = this;
    return child;
  }
  removeChild(child) {
    this.childNodes = this.childNodes.filter(node => node !== child);
  }
}
const createNode = () => new FakeNode();
globalThis.document = { createElement: createNode, createElementNS: createNode };
globalThis.document.createTextNode = createNode;

const { h, render } = await import('preact');
const { useState } = await import('preact/hooks');
const { act } = await import('preact/test-utils');
const { useStatisticsSelectionModel, useStatisticsSelectionSync } = await import(
  '../src/pages/Statistics/components/statisticsView/hooks.js'
);

const day = 24 * 3600;
const shots = [1, 2, 3].map(n => ({
  id: String(n),
  source: 'gaggimate',
  profile: n < 3 ? '9 Bar' : 'Adaptive',
  timestamp: 1787000000 + n * day,
}));
const names = ['9 Bar', 'Adaptive'];
const none = [];
const noPins = {};

function open(mode) {
  const page = {};
  const keys = shots.map(shot => `gaggimate:${shot.id}`);
  const canonical = new Map(shots.map((shot, i) => [keys[i], shot.profile]));
  function Page() {
    const [selectedProfileNames, setSelectedProfileNames] = useState([]);
    const [selectedShotKeys, setSelectedShotKeys] = useState([]);
    const [query, setQuery] = useState('');
    const selection = {
      mode,
      selectedProfileNames,
      setSelectedProfileNames,
      selectedShotKeys,
      setSelectedShotKeys,
    };
    const model = useStatisticsSelectionModel({
      ...selection,
      rawShotCandidates: shots,
      availableProfiles: names,
      rawShotKeyOrder: keys,
      shotKeyToCanonicalProfile: canonical,
      pinnedProfiles: none,
      pinnedShotsByProfile: noPins,
      query,
      dateFromLocal: '',
      dateToLocal: '',
      dateBasisMode: 'auto',
    });
    useStatisticsSelectionSync({
      ...selection,
      ...model,
      metadataLoaded: true,
      shotSource: 'gaggimate',
      profileSource: 'gaggimate',
    });
    Object.assign(page, { model, setQuery });
    return null;
  }
  act(() => render(h(Page), new FakeNode()));
  page.count = () => page.model.candidateFilterState.count;
  page.search = text => act(() => page.setQuery(text));
  return page;
}

test('typing a search and clearing it keeps the chosen profile', () => {
  const page = open('profile');
  act(() => page.model.handleProfileSelectionChange(['9 Bar']));
  assert.equal(page.count(), 2);
  page.search('Adaptive');
  assert.equal(page.count(), 0);
  page.search('');
  assert.deepEqual(page.model.displayedProfileSelection, ['9 Bar']);
  assert.equal(page.count(), 2);
});

test('typing a search and clearing it keeps the chosen shots', () => {
  const page = open('shots');
  const chosen = page.model.shotSelectionItems.map(item => item.id).slice(0, 2);
  act(() => page.model.handleShotSelectionChange(chosen));
  page.search('Adaptive');
  assert.equal(page.count(), 0);
  act(() => page.model.handleShotSelectionChange(page.model.shotSelectionItems.map(i => i.id)));
  page.search('');
  assert.equal(page.count(), 3);
});
