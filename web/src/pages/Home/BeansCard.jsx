import { computed } from '@preact/signals';
import { useLocation } from 'preact-iso';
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

/** Whether the next brew follows a profile or beans, and the review of the last shot. Not there without bags of beans. */
export function BeansCard() {
  const { t } = useLingui();
  const { route } = useLocation();
  const { state, ask } = useBeans();
  const { profiles } = useProfileList();
  const refusalText = useRefusalText();
  if (!state?.beans.some(bean => !bean.archived)) return null;

  const recipe = cleaning.value ? null : findRecipe(state, state.active);
  const profile = profiles.find(({ id }) => id === recipe?.drink.profileId);
  const act = (name, values) =>
    ask(name, values).catch(error => {
      console.error('Beans:', error);
      window.alert(refusalText(error));
    });
  const changeMode = mode => {
    if (mode === 'profile') return recipe && act('select', { bean: '', drink: '' });
    if (recipe) return undefined;
    return state.last ? act('select', state.last) : route('/beans');
  };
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
        <div className='flex-1 basis-44'>
          <Choices
            label={t`Brew with`}
            options={[
              { value: 'profile', label: t`Profile` },
              { value: 'beans', label: t`Beans` },
            ]}
            value={recipe ? 'beans' : 'profile'}
            onChange={changeMode}
          />
        </div>
        <div className='flex min-w-0 flex-1 basis-60 items-center justify-between gap-3'>
          <div className='truncate text-lg font-semibold'>
            {recipe ? recipe.bean.name : machine.value.status.selectedProfile}
          </div>
          <a href={recipe ? '/beans' : '/profiles'} className='btn btn-sm btn-ghost text-primary'>
            <Trans>Change</Trans>
          </a>
        </div>
        {recipe && (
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
      {recipe && (
        <div className='border-base-content/10 border-t pt-3 empty:hidden'>
          <LastShotReview state={state} profiles={profiles} ask={ask} />
        </div>
      )}
    </Card>
  );
}
