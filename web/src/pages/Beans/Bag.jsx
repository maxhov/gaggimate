import { useEffect, useRef, useState } from 'preact/hooks';
import { useLocation, useRoute } from 'preact-iso';
import { Trans, useLingui } from '@lingui/react/macro';
import Card from '../../components/Card.jsx';
import { NumberInput } from '../../components/NumberInput.jsx';
import PageHeader from '../../components/PageHeader.jsx';
import PageLayout from '../../components/PageLayout.jsx';
import { InputGroupField, SettingsFormField } from '../../components/SettingsFormField.jsx';
import { Spinner } from '../../components/Spinner.jsx';
import { useConfirmAction } from '../../hooks/useConfirmAction.js';
import { useBeans } from '../../services/beans.js';
import { useProfileList } from '../../services/hooks.js';
import uuidv4 from '../../utils/uuid.js';
import {
  ChangeText,
  Choices,
  GrindAdvice,
  ReviewSummary,
  ROASTS,
  useRefusalText,
} from './parts.jsx';
import {
  coffeeProfiles,
  findMistake,
  isSettled,
  MAX_DRINKS,
  newBag,
  newDrink,
  suggestProfile,
  withProfile,
} from './recipes.js';

function useMistakeText() {
  const { t } = useLingui();
  return {
    name: t`Give the beans a name.`,
    drink: t`Give every drink a name.`,
    profile: t`Choose a profile for every drink.`,
    temperature: t`The temperature must be within 15 °C of the profile.`,
    dose: t`Coffee in must be between 1 and 40 g.`,
    yield: t`Coffee out must be between 1 and 300 g.`,
    grind: t`The grind setting must be a number.`,
  };
}

function Recipe({ drink, profiles, bagGrind, onChange }) {
  const { t } = useLingui();
  const profile = profiles.find(({ id }) => id === drink.profileId);
  return (
    <div className='grid gap-x-4 sm:grid-cols-2'>
      <SettingsFormField label={t`Name on the display`} htmlFor='drink-name'>
        <input
          id='drink-name'
          className='input w-full'
          maxLength={20}
          value={drink.name}
          onInput={event => onChange({ name: event.currentTarget.value })}
        />
      </SettingsFormField>
      <SettingsFormField label={t`Profile`} htmlFor='drink-profile'>
        <select
          id='drink-profile'
          className='select w-full'
          value={profile ? drink.profileId : ''}
          onChange={event => onChange(withProfile(event.currentTarget.value))}
        >
          {!profile && (
            <option value='' disabled>
              {t`Choose a profile`}
            </option>
          )}
          {profiles.map(({ id, label }) => (
            <option key={id} value={id}>
              {label}
            </option>
          ))}
        </select>
      </SettingsFormField>
      <InputGroupField
        label={t`Temperature`}
        htmlFor='drink-temperature'
        unit='°C'
        helpText={t`All temperatures in the profile move along`}
      >
        <NumberInput
          id='drink-temperature'
          className='grow'
          disabled={!profile}
          value={profile && profile.temperature + drink.temperature}
          onChange={value => onChange({ temperature: value - profile.temperature })}
        />
      </InputGroupField>
      <InputGroupField
        label={t`Own grind setting`}
        htmlFor='drink-grind'
        helpText={t`Leave empty to use the setting of the bag`}
      >
        <NumberInput
          id='drink-grind'
          className='grow'
          min='0'
          placeholder={bagGrind > 0 ? String(bagGrind) : ''}
          value={drink.grind || undefined}
          onChange={value => onChange({ grind: Number.isNaN(value) ? 0 : value })}
        />
      </InputGroupField>
      <InputGroupField label={t`Coffee in`} htmlFor='drink-dose' unit='g'>
        <NumberInput
          id='drink-dose'
          className='grow'
          min='0'
          value={drink.dose}
          onChange={dose => onChange({ dose })}
        />
      </InputGroupField>
      <InputGroupField label={t`Coffee out`} htmlFor='drink-yield' unit='g'>
        <NumberInput
          id='drink-yield'
          className='grow'
          min='0'
          value={drink.yield}
          onChange={value => onChange({ yield: value })}
        />
      </InputGroupField>
    </div>
  );
}

function Learned({ bean, drink, profile, asksReviews, act, disabled }) {
  return (
    <Card>
      <h2 className='text-lg font-semibold'>
        <Trans>What it learned</Trans>
      </h2>
      {asksReviews && isSettled(drink) && (
        <p>
          <Trans>Your last review was good, so it asks nothing until the recipe changes.</Trans>
        </p>
      )}
      {drink.log.length === 0 && !(asksReviews && isSettled(drink)) ? (
        <p className='text-base-content/70'>
          <Trans>Nothing yet. Review a shot and the changes appear here.</Trans>
        </p>
      ) : (
        <ul className='divide-base-content/10 divide-y'>
          {drink.log.map((change, index) => (
            <li
              key={`${change.shot}-${change.revAfter}`}
              className='flex items-center justify-between gap-3 py-3'
            >
              <div>
                <div className='font-semibold'>
                  <ChangeText change={change} profile={profile} />
                </div>
                <div className='text-base-content/70 text-sm'>
                  {change.time > 0 && <>{new Date(change.time * 1000).toLocaleDateString()} · </>}
                  <ReviewSummary change={change} />
                </div>
              </div>
              {index === 0 && !drink.advice && change.revAfter === drink.rev && (
                <button
                  type='button'
                  className='btn btn-ghost text-primary'
                  disabled={disabled}
                  onClick={() => act('undo', { bean: bean.id, drink: drink.id })}
                >
                  <Trans>Undo</Trans>
                </button>
              )}
            </li>
          ))}
        </ul>
      )}
    </Card>
  );
}

export function Bag() {
  const { t, i18n } = useLingui();
  const { route } = useLocation();
  const { params } = useRoute();
  const { state, ask } = useBeans();
  const { profiles: allProfiles, loading } = useProfileList();
  const mistakes = useMistakeText();
  const refusalText = useRefusalText();
  const deletion = useConfirmAction();
  const [draft, setDraft] = useState(null); // what was typed and not saved yet
  const [profileChosen, setProfileChosen] = useState(false);
  const [drinkId, setDrinkId] = useState(null);
  const [error, setError] = useState(null);
  const [saving, setSaving] = useState(false);
  const isNew = params.id === 'new';
  const stored = state?.beans.find(({ id }) => id === params.id);
  const profiles = coffeeProfiles(allProfiles);

  const fresh = useRef(null);
  if (isNew && !fresh.current && !loading) fresh.current = newBag(allProfiles);
  useEffect(() => {
    setDraft(null);
    setDrinkId(null);
    setError(null);
    setProfileChosen(false);
  }, [params.id]);

  if (!state || loading)
    return (
      <div className='flex justify-center p-12'>
        <Spinner size={8} />
      </div>
    );
  const bean = draft ?? (isNew ? fresh.current : stored);
  if (!bean)
    return (
      <PageLayout variant='narrow'>
        <PageHeader title={t`Beans not found`} />
        <a href='/beans' className='btn self-start'>
          <Trans>All beans</Trans>
        </a>
      </PageLayout>
    );

  const activeDrink = state.active?.bean === params.id ? state.active.drink : null;
  const drink = bean.drinks.find(({ id }) => id === (drinkId ?? activeDrink)) ?? bean.drinks[0];
  const storedDrink = stored?.drinks.find(({ id }) => id === drink.id);
  const profile = profiles.find(({ id }) => id === drink.profileId);
  const change = values => setDraft({ ...bean, ...values });
  const changeDrink = values => {
    if ('profileId' in values) setProfileChosen(true);
    change({
      drinks: bean.drinks.map(item => (item.id === drink.id ? { ...item, ...values } : item)),
    });
  };
  const changeRoast = roast => {
    const suggestion = suggestProfile(allProfiles, roast);
    // Only a new bag follows the roast, and only until a profile is picked.
    if (!isNew || profileChosen || !suggestion) return change({ roast });
    change({
      roast,
      drinks: bean.drinks.map(item => ({ ...item, ...withProfile(suggestion.id) })),
    });
  };
  const addDrink = () => {
    const id = uuidv4().slice(0, 8);
    change({ drinks: [...bean.drinks, newDrink(id, t`Drink`, profile, 36)] });
    setDrinkId(id);
  };

  const act = async (name, values) => {
    setSaving(true);
    setError(null);
    try {
      return await ask(name, values);
    } catch (reason) {
      console.error('Beans:', reason);
      setError(refusalText(reason));
      return null;
    } finally {
      setSaving(false);
    }
  };
  const save = async event => {
    event.preventDefault();
    const mistake = findMistake(bean);
    if (mistake) {
      setError(mistakes[mistake]);
      return;
    }
    const answer = await act('save', { beans: bean });
    if (!answer) return;
    setDraft(null);
    if (isNew) {
      if (!state.active) await act('select', { bean: answer.id, drink: drink.id });
      route('/beans', true);
    }
  };
  const remove = async () => {
    if (await act('delete', { id: stored.id })) route('/beans', true);
  };
  const inUse = state.active?.bean === stored?.id && state.active?.drink === drink.id;

  return (
    <PageLayout variant='narrow'>
      <PageHeader title={isNew ? t`Add a bag` : stored?.name} />
      <form onSubmit={save} noValidate className='flex flex-col gap-4'>
        <Card>
          <SettingsFormField label={t`Name`} htmlFor='bean-name'>
            <input
              id='bean-name'
              className='input w-full'
              maxLength={40}
              value={bean.name}
              onInput={event => change({ name: event.currentTarget.value })}
            />
          </SettingsFormField>
          <div className='mb-3'>
            <div className='mb-1 text-sm font-medium'>
              <Trans>Roast</Trans>
            </div>
            <Choices
              label={t`Roast`}
              options={Object.entries(ROASTS).map(([value, label]) => ({
                value,
                label: i18n._(label),
              }))}
              value={bean.roast}
              onChange={changeRoast}
            />
          </div>
          <SettingsFormField
            label={t`Grind setting`}
            htmlFor='bean-grind'
            helpText={t`The number on your grinder. Leave empty if it has none.`}
          >
            <NumberInput
              id='bean-grind'
              className='input w-full max-w-40'
              min='0'
              value={bean.grind || undefined}
              onChange={value => change({ grind: Number.isNaN(value) ? 0 : value })}
            />
          </SettingsFormField>
        </Card>
        <Card>
          <Choices
            label={t`Drink`}
            options={bean.drinks.map(({ id, name }) => ({ value: id, label: name || '…' }))}
            value={drink.id}
            onChange={setDrinkId}
          />
          <div className='mt-3'>
            <Recipe
              key={drink.id}
              drink={drink}
              profiles={profiles}
              bagGrind={bean.grind}
              onChange={changeDrink}
            />
          </div>
          <div className='flex flex-wrap gap-2'>
            {bean.drinks.length < MAX_DRINKS && (
              <button type='button' className='btn btn-sm' onClick={addDrink}>
                <Trans>Add a drink</Trans>
              </button>
            )}
            {bean.drinks.length > 1 && (
              <button
                type='button'
                className='btn btn-sm btn-ghost'
                onClick={() => change({ drinks: bean.drinks.filter(({ id }) => id !== drink.id) })}
              >
                <Trans>Remove this drink</Trans>
              </button>
            )}
          </div>
        </Card>
        {error && (
          <p role='alert' className='text-error'>
            {error}
          </p>
        )}
        <div className='flex flex-wrap gap-2'>
          <button type='submit' className='btn btn-primary' disabled={saving || (!draft && !isNew)}>
            <Trans>Save</Trans>
          </button>
          {(draft || isNew) && (
            <button
              type='button'
              className='btn btn-ghost'
              onClick={() => (isNew ? route('/beans') : (setDraft(null), setError(null)))}
            >
              <Trans>Cancel</Trans>
            </button>
          )}
          {storedDrink && !draft && !inUse && !stored.archived && (
            <button
              type='button'
              className='btn'
              disabled={saving}
              onClick={() => act('select', { bean: stored.id, drink: drink.id })}
            >
              <Trans>Use this</Trans>
            </button>
          )}
        </div>
      </form>
      {storedDrink?.advice && (
        <Card>
          <GrindAdvice bean={stored} drink={storedDrink} act={act} />
        </Card>
      )}
      {storedDrink && (
        <Learned
          bean={stored}
          drink={storedDrink}
          profile={profiles.find(({ id }) => id === storedDrink.profileId)}
          asksReviews={state.askReviews}
          act={act}
          disabled={saving || !!draft}
        />
      )}
      {stored && (
        <div className='flex flex-wrap gap-2'>
          <button
            type='button'
            className='btn'
            disabled={saving || !!draft}
            onClick={() => act('save', { beans: { ...stored, archived: !stored.archived } })}
          >
            {stored.archived ? <Trans>Take back</Trans> : <Trans>Put away</Trans>}
          </button>
          <button
            type='button'
            className={`btn ${deletion.armed ? 'btn-error' : 'btn-ghost text-error'}`}
            disabled={saving}
            onClick={() => deletion.armOrRun(remove)}
          >
            {deletion.armed ? (
              <Trans>Really delete, with all it learned?</Trans>
            ) : (
              <Trans>Delete</Trans>
            )}
          </button>
        </div>
      )}
    </PageLayout>
  );
}
