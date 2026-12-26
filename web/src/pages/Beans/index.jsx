import { useState } from 'preact/hooks';
import { useLocation } from 'preact-iso';
import { Trans, useLingui } from '@lingui/react/macro';
import Card from '../../components/Card.jsx';
import { NumberInput } from '../../components/NumberInput.jsx';
import PageHeader from '../../components/PageHeader.jsx';
import PageLayout from '../../components/PageLayout.jsx';
import { SettingsFormField, ToggleField } from '../../components/SettingsFormField.jsx';
import { Spinner } from '../../components/Spinner.jsx';
import { useBeans } from '../../services/beans.js';
import { useProfileList } from '../../services/hooks.js';
import { GrindAdvice, LastShotReview, ROASTS, useRefusalText } from './parts.jsx';
import { findRecipe } from './recipes.js';

function Bag({ bean, active, act }) {
  const { t, i18n } = useLingui();
  const inUse = active?.bean === bean.id;
  return (
    <li className='bg-base-100 flex items-center justify-between gap-3 rounded-2xl p-4 shadow-sm'>
      <a href={`/beans/${bean.id}`} className='min-w-0 flex-1'>
        <span className='block truncate text-lg font-semibold'>{bean.name}</span>
        <span className='text-base-content/70 block text-sm'>
          {i18n._(ROASTS[bean.roast])}
          {inUse && <> · {t`in use`}</>}
        </span>
      </a>
      {bean.archived ? (
        <button
          type='button'
          className='btn btn-ghost text-primary'
          onClick={() => act('save', { beans: { ...bean, archived: false } })}
        >
          <Trans>Take back</Trans>
        </button>
      ) : inUse ? (
        <button
          type='button'
          className='btn btn-ghost text-primary'
          onClick={() => act('select', { bean: '', drink: '' })}
        >
          <Trans>Stop using</Trans>
        </button>
      ) : (
        <button
          type='button'
          className='btn btn-ghost text-primary'
          onClick={() => act('select', { bean: bean.id, drink: bean.drinks[0].id })}
        >
          <Trans>Use</Trans>
        </button>
      )}
    </li>
  );
}

function GrinderSettings({ grinder, act }) {
  const { t } = useLingui();
  const [typed, setTyped] = useState(null);
  const step = typed > 0 && typed <= 100 ? typed : grinder.step;
  const save = values => act('grinder', { ...grinder, step, ...values }).then(() => setTyped(null));
  return (
    <Card>
      <h2 className='text-lg font-semibold'>
        <Trans>Your grinder</Trans>
      </h2>
      <SettingsFormField
        label={t`One small step`}
        htmlFor='grinder-step'
        helpText={t`How much the grind setting changes in one step of advice`}
      >
        <NumberInput
          id='grinder-step'
          className='input w-full max-w-40'
          min='0'
          value={typed ?? grinder.step}
          onChange={setTyped}
          onBlur={() => typed !== null && save()}
        />
      </SettingsFormField>
      <ToggleField
        label={t`A lower number is finer`}
        htmlFor='grinder-direction'
        checked={grinder.lowerIsFiner}
        onChange={() => save({ lowerIsFiner: !grinder.lowerIsFiner })}
      />
    </Card>
  );
}

function ReviewSettings({ askReviews, act }) {
  const { t } = useLingui();
  return (
    <Card>
      <h2 className='text-lg font-semibold'>
        <Trans>Reviews</Trans>
      </h2>
      <ToggleField
        label={t`Ask how the coffee was`}
        htmlFor='ask-reviews'
        checked={askReviews}
        onChange={() => act('reviews', { ask: !askReviews })}
        helpText={t`It asks after a shot until the coffee is good. When this is off, you can still review the last shot yourself.`}
      />
    </Card>
  );
}

export function Beans() {
  const { t } = useLingui();
  const { route } = useLocation();
  const { state, ask } = useBeans();
  const { profiles } = useProfileList();
  const refusalText = useRefusalText();
  if (!state)
    return (
      <div className='flex justify-center p-12'>
        <Spinner size={8} />
      </div>
    );

  const act = (name, values) =>
    ask(name, values).catch(error => {
      console.error('Beans:', error);
      window.alert(refusalText(error));
    });
  const recipe = findRecipe(state, state.active);
  const list = bags => (
    <ul className='flex flex-col gap-3'>
      {bags.map(bean => (
        <Bag key={bean.id} bean={bean} active={state.active} act={act} />
      ))}
    </ul>
  );
  const open = state.beans.filter(bean => !bean.archived);
  const putAway = state.beans.filter(bean => bean.archived);

  return (
    <PageLayout variant='narrow'>
      <PageHeader
        title={t`Beans`}
        actions={
          <button type='button' className='btn btn-primary' onClick={() => route('/beans/new')}>
            <Trans>Add a bag</Trans>
          </button>
        }
      />
      <div className='flex flex-col gap-4'>
        <div className='bg-base-100 rounded-2xl p-4 shadow-sm empty:hidden'>
          <LastShotReview state={state} profiles={profiles} ask={ask} />
        </div>
        {recipe?.drink.advice && (
          <Card>
            <GrindAdvice {...recipe} act={act} />
          </Card>
        )}
        {open.length > 0 ? (
          list(open)
        ) : (
          <p className='text-base-content/70 max-w-prose'>
            <Trans>
              Add the beans you have. The machine then remembers the best settings for each bag and
              learns from your reviews.
            </Trans>
          </p>
        )}
        {putAway.length > 0 && (
          <>
            <h2 className='mt-2 text-lg font-semibold'>
              <Trans>Put away</Trans>
            </h2>
            {list(putAway)}
          </>
        )}
      </div>
      {state.beans.length > 0 && (
        <>
          <ReviewSettings askReviews={state.askReviews} act={act} />
          <GrinderSettings grinder={state.grinder} act={act} />
        </>
      )}
    </PageLayout>
  );
}
