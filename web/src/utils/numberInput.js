/**
 * The text a number field shows: what was typed for as long as it means the value on the page ("2.0" on the way to
 * "2.05", or nothing for 0), or else that value. `text` is null until something is typed.
 */
export function shownNumber(text, value) {
  if (text !== null && (Number.parseFloat(text) || 0) === (value || 0)) return text;
  return value == null || Number.isNaN(value) ? '' : String(value);
}
