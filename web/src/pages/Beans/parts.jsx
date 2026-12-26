import { useState } from 'preact/hooks';
import { msg } from '@lingui/core/macro';
import { Trans, useLingui } from '@lingui/react/macro';
import { describeChange, findRecipe, isSettled } from './recipes.js';

export const ROASTS = {
  light: msg`Light roast`,
  medium: msg`Medium roast`,
  dark: msg`Dark roast`,
};

/** A row of choices of which one is picked. `options` holds { value, label }. */
export function Choices({ label, options, value, onChange, disabled }) {
  return (
    <div
      role='radiogroup'
      aria-label={label}
      className='bg-base-200 grid auto-cols-fr grid-flow-col gap-1 rounded-xl p-1'
    >
      {options.map(option => (
        <button
          key={option.value}
          type='button'
          role='radio'
          aria-checked={option.value === value}
          disabled={disabled}
          onClick={() => onChange(option.value)}
          className={`min-h-11 min-w-0 cursor-pointer truncate rounded-lg px-2 text-sm transition-colors ${
            option.value === value
              ? 'bg-primary text-primary-content font-semibold'
              : 'hover:bg-base-content/10'
          }`}
        >
          {option.label}
        </button>
      ))}
    </div>
  );
}

function useTasteOptions() {
  const { t } = useLingui();
  return {
    tastes: [
      { value: 'sour', label: t`Sour` },
      { value: 'balanced', label: t({ message: 'Good', context: 'taste of a shot' }) },
      { value: 'bitter', label: t`Bitter` },
    ],
    strengths: [
      { value: 'weak', label: t({ message: 'Weak', context: 'strength of a shot' }) },
      { value: 'balanced', label: t({ message: 'Good', context: 'strength of a shot' }) },
      { value: 'strong', label: t({ message: 'Strong', context: 'strength of a shot' }) },
    ],
  };
}

export function ChangeText({ change, profile }) {
  const { kind, step, from, to } = describeChange(change, profile?.temperature);
  const values = from && (
    <span className='whitespace-nowrap'>
      {from} → {to}
    </span>
  );
  if (kind === 'yield')
    return (
      <>
        <Trans>Coffee out</Trans>: {values}
      </>
    );
  if (kind === 'temperature')
    return (
      <>
        {step === 'cooler' ? <Trans>Cooler</Trans> : <Trans>Warmer</Trans>}
        {values && <>: {values}</>}
      </>
    );
  return (
    <>
      {step === 'coarser' ? <Trans>Grind coarser</Trans> : <Trans>Grind finer</Trans>}
      {values && <>: {values}</>}
    </>
  );
}

export function ReviewSummary({ change }) {
  const { tastes, strengths } = useTasteOptions();
  const label = (options, value) => options.find(option => option.value === value)?.label;
  return (
    <>
      <Trans>Taste</Trans>: {label(tastes, change.taste)} · <Trans>Strength</Trans>:{' '}
      {label(strengths, change.strength)}
    </>
  );
}

export function ReviewResult({ result, profile, asksAgain }) {
  if (!result.found) return <Trans>Saved.</Trans>;
  if (result.outdated)
    return <Trans>Saved. The recipe changed after this shot, so nothing changes now.</Trans>;
  switch (result.outcome) {
    case 'keep':
      return asksAgain ? (
        <Trans>Keep it like this. No more questions until the recipe changes.</Trans>
      ) : (
        <Trans>Keep it like this. Nothing changes.</Trans>
      );
    case 'check-puck':
      return (
        <Trans>
          Bitter and weak: water found an easy way through the coffee. Spread and tamp evenly.
          Nothing changes.
        </Trans>
      );
    case 'stuck':
      return (
        <Trans>No more small steps to try. Another profile may suit these beans better.</Trans>
      );
    case 'too-cold':
      return (
        <Trans>The machine was too cold, so nothing changes. Give it more time to warm up.</Trans>
      );
    case 'too-short':
      return <Trans>The shot was too short, so nothing changes.</Trans>;
    default:
      return (
        <>
          <Trans>Next time</Trans>: <ChangeText change={result} profile={profile} />
        </>
      );
  }
}

/** Asks how the last shot was, and tells what the machine does with the answer. */
export function LastShotReview({ state, profiles, ask }) {
  const { t } = useLingui();
  const { tastes, strengths } = useTasteOptions();
  const [answer, setAnswer] = useState({});
  const [done, setDone] = useState(null);
  const [saving, setSaving] = useState(false);
  const [failedShot, setFailedShot] = useState(null);
  const [wantedShot, setWantedShot] = useState(null);
  const { pending } = state;
  const shot = pending?.shot;
  const given = answer.shot === shot ? answer : { shot };

  const failure = (
    <p role='alert' className='text-error text-sm'>
      <Trans>Could not save the review. Please try again.</Trans>
    </p>
  );

  if (!pending) {
    if (!done && failedShot === null) return null;
    const close = () => {
      setDone(null);
      setFailedShot(null);
    };
    return (
      <div className='flex items-center justify-between gap-3'>
        {done ? (
          <p role='status'>
            <ReviewResult {...done} asksAgain={state.askReviews} />
          </p>
        ) : (
          failure
        )}
        <button type='button' className='btn btn-sm' onClick={close}>
          <Trans>OK</Trans>
        </button>
      </div>
    );
  }

  const recipe = findRecipe(state, pending);
  const settled = recipe && isSettled(recipe.drink);
  if (recipe && (settled || !state.askReviews) && wantedShot !== shot)
    return (
      <div className='flex flex-wrap items-center justify-between gap-3'>
        <p className='text-base-content/70 text-sm'>
          {recipe.bean.name} · {recipe.drink.name}
          {settled && (
            <>
              : <Trans>good as it is</Trans>
            </>
          )}
        </p>
        <button type='button' className='btn btn-sm' onClick={() => setWantedShot(shot)}>
          <Trans>Review last shot</Trans>
        </button>
      </div>
    );
  const save = async () => {
    setSaving(true);
    setFailedShot(null);
    try {
      const { result } = await ask('review', {
        shot,
        taste: given.taste,
        strength: given.strength,
      });
      // Grind advice for the beans in use is already on the page.
      const shown =
        ['finer', 'coarser'].includes(result.step) &&
        state.active?.bean === pending.bean &&
        state.active?.drink === pending.drink;
      const profile = profiles.find(({ id }) => id === recipe?.drink.profileId);
      setDone(shown ? null : { result, profile });
    } catch (error) {
      console.error('Failed to save the review:', error);
      setFailedShot(shot);
    } finally {
      setSaving(false);
    }
  };

  return (
    <div className='flex flex-col gap-3'>
      <div>
        <h2 className='text-lg font-semibold'>
          <Trans>How was your last shot?</Trans>
        </h2>
        {recipe && (
          <p className='text-base-content/70 text-sm'>
            {recipe.bean.name} · {recipe.drink.name}
          </p>
        )}
      </div>
      <div className='grid gap-3 md:grid-cols-2'>
        <div>
          <div className='mb-1 text-sm'>
            <Trans>Taste</Trans>
          </div>
          <Choices
            label={t`Taste`}
            options={tastes}
            value={given.taste}
            onChange={taste => setAnswer({ ...given, taste })}
          />
        </div>
        <div>
          <div className='mb-1 text-sm'>
            <Trans>Strength</Trans>
          </div>
          <Choices
            label={t`Strength`}
            options={strengths}
            value={given.strength}
            onChange={strength => setAnswer({ ...given, strength })}
          />
        </div>
      </div>
      {failedShot === shot && failure}
      <button
        type='button'
        className='btn btn-primary md:self-end'
        disabled={!given.taste || !given.strength || saving}
        onClick={save}
      >
        <Trans>Save review</Trans>
      </button>
    </div>
  );
}

/** What to tell when the machine refused something. */
export function useRefusalText() {
  const { t } = useLingui();
  return error => {
    if (error.message === 'Profile not found')
      return t`The profile of this drink was deleted. Open the bag and choose another one.`;
    if (error.message === 'Changed in the meantime')
      return t`The machine changed this recipe while you were editing. Cancel to see the new values.`;
    return t`That did not work. Please try again.`;
  };
}

/** The machine cannot turn the grinder, so this waits until someone did. */
export function GrindAdvice({ bean, drink, act }) {
  if (!drink.advice) return null;
  const recipe = { bean: bean.id, drink: drink.id };
  return (
    <div className='flex flex-wrap items-center justify-between gap-3'>
      <div>
        <div className='font-semibold'>
          <ChangeText change={drink.advice} />
        </div>
        <div className='text-base-content/70 text-sm'>
          <Trans>Set your grinder before the next shot</Trans>
        </div>
      </div>
      <div className='flex gap-2'>
        <button type='button' className='btn' onClick={() => act('undo', recipe)}>
          <Trans>Ignore</Trans>
        </button>
        <button type='button' className='btn btn-primary' onClick={() => act('grind-done', recipe)}>
          <Trans>Done</Trans>
        </button>
      </div>
    </div>
  );
}
