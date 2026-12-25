import assert from 'node:assert/strict';
import test from 'node:test';
import { build } from 'vite';

// The display opens a new connection for every file and accepts only 5 at the same moment. A page of many small files
// overruns it, so that parts of the page arrive late or not at all.
const MAX_FILES_AT_ONCE = 5;

async function buildPages() {
  const { output } = await build({ logLevel: 'silent', build: { write: false } });
  const chunks = new Map(output.filter(o => o.type === 'chunk').map(o => [o.fileName, o]));
  const withImports = (fileName, seen = new Set()) => {
    if (!seen.has(fileName)) {
      seen.add(fileName);
      chunks.get(fileName).imports.forEach(name => withImports(name, seen));
    }
    return seen;
  };
  const entry = [...chunks.values()].find(chunk => chunk.isEntry);
  const first = withImports(entry.fileName);
  const pages = [...chunks.values()]
    .filter(
      chunk => chunk.isDynamicEntry && /\/src\/(pages|app)\//.test(chunk.facadeModuleId ?? ''),
    )
    .map(chunk => ({
      name: chunk.facadeModuleId.split('/src/')[1],
      files: [...withImports(chunk.fileName)].filter(name => !first.has(name)).length,
    }));
  return { first: first.size, pages };
}

test('a page needs only a few files at the same moment', async () => {
  const { first, pages } = await buildPages();
  assert.ok(first < MAX_FILES_AT_ONCE, `the start needs ${first} script files, next to its styles`);
  assert.ok(
    pages.some(page => page.name.startsWith('pages/Home/')),
    'the home page is a file of its own',
  );
  const tooMany = pages.filter(page => page.files >= MAX_FILES_AT_ONCE);
  assert.deepEqual(tooMany, [], 'pages with too many files');
});
