import { existsSync } from 'node:fs';
import { registerHooks } from 'node:module';
import { fileURLToPath } from 'node:url';

// Lets plain Node load page modules: Lingui macros return their text, and imports may leave out ".js" like in Vite.
const macros = `
const text = (value, ...values) =>
  value?.raw ? String.raw(value, ...values) : (value?.message ?? String(value));
export const t = text, msg = text, plural = (value, forms) => value + forms.other;
export const useLingui = () => ({ t: text, i18n: { _: text } });
export const Trans = ({ children }) => children;
`;
// What ApiService only gets from Vite or the phone app.
const stubs = {
  '/utils/warnings.js': 'export const parseWarningStates = () => ({});',
  '/app/platform.js': "export const isApp = false; export const nativePlatform = () => 'web';",
  '/app/machines.js': 'export const machineSocketUrl = () => null;',
};
registerHooks({
  resolve(specifier, context, next) {
    const stub = Object.keys(stubs).find(suffix => specifier.endsWith(suffix));
    if (stub)
      return { url: `data:text/javascript,${encodeURIComponent(stubs[stub])}`, shortCircuit: true };
    if (specifier.startsWith('@lingui/') && specifier.endsWith('/macro'))
      return { url: `data:text/javascript,${encodeURIComponent(macros)}`, shortCircuit: true };
    if (/\/i18n(\.js)?$/.test(specifier))
      return {
        url: 'data:text/javascript,export const i18n = { _: text => text };',
        shortCircuit: true,
      };
    if (specifier.startsWith('.') && !/\.(js|jsx|json)$/.test(specifier)) {
      const url = new URL(`${specifier}.js`, context.parentURL);
      if (existsSync(fileURLToPath(url))) return { url: url.href, shortCircuit: true };
    }
    return next(specifier, context);
  },
});
