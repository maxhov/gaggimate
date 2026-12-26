import { isSystemProfile } from '../../utils/systemProfiles.js';

export const MAX_DRINKS = 4;

const FITTING_PROFILES = {
  light: [/adaptive v3/i, /adaptive/i, /bloom/i],
  medium: [/lm leva.*92/i, /lm leva/i, /adaptive/i],
  dark: [/cremina/i, /lever/i, /lm leva/i],
};

export const coffeeProfiles = profiles =>
  profiles.filter(profile => !profile.utility && !isSystemProfile(profile.id));

/** The profile on the machine that suits a roast best, or else the one in use. */
export function suggestProfile(profiles, roast) {
  const usable = coffeeProfiles(profiles);
  for (const name of FITTING_PROFILES[roast] ?? []) {
    const found = usable.find(profile => name.test(profile.label));
    if (found) return found;
  }
  return usable.find(profile => profile.selected) ?? usable[0];
}

/** What changes in a drink with another profile: what was adjusted belongs to the profile from before. */
export const withProfile = profileId => ({ profileId, temperature: 0, time: 0 });

export function newDrink(id, name, profile, yieldWeight) {
  return {
    id,
    name,
    profileId: profile?.id ?? '',
    temperature: 0,
    dose: 18,
    yield: yieldWeight,
    grind: 0,
  };
}

// The display has no other letters than A to Z, so these names are not translated.
export function newBag(profiles) {
  const profile = suggestProfile(profiles, 'medium');
  return {
    name: '',
    roast: 'medium',
    grind: 0,
    archived: false,
    drinks: [
      newDrink('espresso', 'Espresso', profile, 36),
      newDrink('cappuccino', 'Cappuccino', profile, 30),
    ],
  };
}

export const grindOf = (bean, drink) => drink.grind || bean.grind;

/** Good as it is, so there is no need to ask for reviews until the recipe changes. */
export const isSettled = drink => drink.settled > 0 && drink.settled === drink.rev;

export const shortNumber = value => String(Number(value.toFixed(2)));

export function findRecipe(state, selection) {
  const bean = selection && state?.beans.find(({ id }) => id === selection.bean);
  const drink = bean?.drinks.find(({ id }) => id === selection.drink);
  return drink ? { bean, drink } : null;
}

/**
 * What a change did: `kind` is 'temperature', 'yield' or 'grind', with the values before and after.
 * Without a known grind setting or profile there are no values, only the step.
 */
export function describeChange({ step, before, after }, profileTemperature) {
  const show = (from, to, unit) => ({
    from: `${shortNumber(from)}${unit}`,
    to: `${shortNumber(to)}${unit}`,
  });
  if (Math.abs(after.yield - before.yield) > 0.01)
    return { kind: 'yield', step, ...show(before.yield, after.yield, ' g') };
  if (Math.abs(after.temperature - before.temperature) > 0.01)
    return {
      kind: 'temperature',
      step,
      ...(profileTemperature > 0 &&
        show(
          profileTemperature + before.temperature,
          profileTemperature + after.temperature,
          ' °C',
        )),
    };
  return {
    kind: 'grind',
    step,
    ...(before.grind > 0 && after.grind > 0 && show(before.grind, after.grind, '')),
  };
}

/** The first number that is missing or impossible, as the field's name; null when the bag can be saved. */
export function findMistake(bean) {
  if (!bean.name.trim()) return 'name';
  const inRange = (value, min, max) => Number.isFinite(value) && value >= min && value <= max;
  if (!inRange(bean.grind, 0, 10000)) return 'grind';
  for (const drink of bean.drinks) {
    if (!drink.name.trim()) return 'drink';
    if (!drink.profileId) return 'profile';
    if (!inRange(drink.temperature, -15, 15)) return 'temperature';
    if (!inRange(drink.dose, 1, 40)) return 'dose';
    if (!inRange(drink.yield, 1, 300)) return 'yield';
    if (!inRange(drink.grind, 0, 10000)) return 'grind';
  }
  return null;
}
