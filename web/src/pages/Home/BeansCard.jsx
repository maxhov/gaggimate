import { computed } from '@preact/signals';
import { Trans, useLingui } from '@lingui/react/macro';
import Card from '../../components/Card.jsx';
import { machine } from '../../services/ApiService.js';
import { useBeans } from '../../services/beans.js';
import { useProfileList } from '../../services/hooks.js';
import { isSystemProfile } from '../../utils/systemProfiles.js';
import { Choices, GrindAdvice, LastShotReview, useRefusalText } from '../Beans/parts.jsx';
import { findRecipe, grindOf, shortNumber } from '../Beans/recipes.js';

// The next brew is not coffee, so the recipe would be misleading.
const cleaning = computed(() => isSystemProfile(machine.value.status.selectedProfileId));

/** The beans in use, and the review of the last shot. Not there without bags of beans. */
export function BeansCard() {
  const { t } = useLingui();
  const { state, ask } = useBeans();
  const { profiles } = useProfileList();
  const refusalText = useRefusalText();
  if (!state?.beans.some(bean => !bean.archived)) return null;

  const recipe = findRecipe(state, state.active);
  const profile = profiles.find(({ id }) => id === recipe?.drink.profileId);
  const act = (name, values) =>
    ask(name, values).catch(error => {
      console.error('Beans:', error);
      window.alert(refusalText(error));
    });
  const values = recipe && [
    [t`Grind`, grindOf(recipe.bean, recipe.drink) || '—'],
    [t`In`, `${shortNumber(recipe.drink.dose)} g`],
    [t`Out`, `${shortNumber(recipe.drink.yield)} g`],
    [
      t`Temperature`,
      profile ? `${shortNumber(profile.temperature + recipe.drink.temperature)} °C` : '—',
    ],
  ];

  return (
    <Card className='mb-4 shrink-0'>
      <div className='flex flex-wrap items-center gap-x-6 gap-y-3'>
        <div className='flex min-w-0 flex-1 basis-48 items-center justify-between gap-3'>
          <div className='min-w-0'>
            <div className='text-base-content/70 text-sm'>
              <Trans>Beans</Trans>
            </div>
            <div className='truncate text-lg font-semibold'>
              {recipe ? recipe.bean.name : <Trans>None selected</Trans>}
            </div>
          </div>
          <a href='/beans' className='btn btn-sm btn-ghost text-primary'>
            {recipe ? <Trans>Change</Trans> : <Trans>Choose</Trans>}
          </a>
        </div>
        {recipe && !cleaning.value && (
          <>
            <div className='flex-1 basis-64'>
              <Choices
                label={t`Drink`}
                options={recipe.bean.drinks.map(({ id, name }) => ({ value: id, label: name }))}
                value={recipe.drink.id}
                onChange={drink => act('select', { bean: recipe.bean.id, drink })}
              />
            </div>
            <dl className='flex flex-1 basis-64 justify-between gap-4 text-center'>
              {values.map(([label, value]) => (
                <div key={label}>
                  <dt className='text-base-content/70 text-sm'>{label}</dt>
                  <dd className='font-semibold whitespace-nowrap'>{value}</dd>
                </div>
              ))}
            </dl>
          </>
        )}
      </div>
      {recipe?.drink.advice && (
        <div className='border-base-content/10 border-t pt-3'>
          <GrindAdvice {...recipe} act={act} />
        </div>
      )}
      <div className='border-base-content/10 border-t pt-3 empty:hidden'>
        <LastShotReview state={state} profiles={profiles} ask={ask} />
      </div>
    </Card>
  );
}
