import assert from 'node:assert/strict';
import test from 'node:test';
import { createServer } from 'vite';

// The dashboard hands every panel only what its list in panelDefinitions.js names. A value missing there does not fail:
// the panel just never sees it, and a flush went on after its button was released.
const FROM_THE_SIDEBAR = ['inCard', 'compact'];

// Node cannot load the icon packages the way Vite does, and the icons do not matter here.
const withoutIcons = {
  name: 'without-icons',
  enforce: 'pre',
  resolveId: id => (id.startsWith('@fortawesome/') ? `\0${id}` : undefined),
  load: id =>
    id.startsWith('\0@fortawesome/')
      ? `export const ${id.split('/').at(-1).replace(/\W/g, '')} = {}; export const FontAwesomeIcon = () => null;`
      : undefined,
};

test('every panel gets all the values it uses', async () => {
  const vite = await createServer({
    logLevel: 'silent',
    server: { middlewareMode: true, ws: false },
    appType: 'custom',
    plugins: [withoutIcons],
    ssr: { noExternal: [/^@fortawesome/] },
  });
  try {
    const { PANEL_DEFINITIONS } = await vite.ssrLoadModule('/src/utils/panelDefinitions.js');
    const panels = PANEL_DEFINITIONS.filter(panel => panel.component?.propTypes);
    assert.ok(
      panels.some(panel => panel.id === 'action'),
      'the panel with the flush button is checked',
    );
    const missing = panels.flatMap(panel => {
      const given = Object.keys(panel.props({}));
      return Object.keys(panel.component.propTypes)
        .filter(name => !given.includes(name) && !FROM_THE_SIDEBAR.includes(name))
        .map(name => `${panel.id}: ${name}`);
    });
    assert.deepEqual(missing, []);
  } finally {
    await vite.close();
  }
});
