import { useLocation, useRoute } from 'preact-iso';
import { useCallback, useEffect, useRef, useState, useContext } from 'preact/hooks';
import {
  CategoryScale,
  Chart,
  Filler,
  Legend,
  LinearScale,
  LineController,
  LineElement,
  PointElement,
  TimeScale,
} from 'chart.js';
import { ProfileTypeSelection } from './ProfileTypeSelection.jsx';
import { StandardProfileForm } from './StandardProfileForm.jsx';
import { ApiServiceContext, machine } from '../../services/ApiService.js';
import { useProfileList } from '../../services/hooks.js';
import { computed } from '@preact/signals';
import { Spinner } from '../../components/Spinner.jsx';
import { ExtendedProfileForm } from './ExtendedProfileForm.jsx';
import { newProfileId, saveProfile } from './saveProfile.js';
import { Trans, useLingui } from '@lingui/react/macro';

Chart.register(
  LineController,
  TimeScale,
  LinearScale,
  CategoryScale,
  PointElement,
  LineElement,
  Filler,
  Legend,
);

const connected = computed(() => machine.value.connected);
const pressureAvailable = computed(() => machine.value.capabilities.pressure);

export function ProfileEdit() {
  const { t } = useLingui();
  const apiService = useContext(ApiServiceContext);
  const { invalidate: invalidateProfiles } = useProfileList();
  const location = useLocation();
  const [loading, setLoading] = useState(true);
  const [saving, setSaving] = useState(false);
  const { params } = useRoute();
  const [data, setData] = useState(null);
  const [saveError, setSaveError] = useState(null);
  const loadedId = useRef(null);
  const newId = useRef(null); // for a profile that the machine does not have yet
  useEffect(() => {
    // A reconnect must not replace what the user is editing
    if (loadedId.current === params.id) return;
    async function fetchData() {
      if (params.id === 'new') {
        loadedId.current = params.id;
        newId.current = newProfileId();
        setData({
          label: 'New Profile',
          description: '',
          temperature: 93,
          phases: [
            {
              name: 'Pump',
              phase: 'preinfusion',
              valve: 1,
              pump: 100,
              duration: 3,
              transition: {
                type: 'instant',
                duration: 0,
                adaptive: true,
              },
              targets: [],
            },
            {
              name: 'Bloom',
              phase: 'preinfusion',
              valve: 1,
              pump: 0,
              duration: 5,
              transition: {
                type: 'instant',
                duration: 0,
                adaptive: true,
              },
              targets: [],
            },
            {
              name: 'Pump',
              phase: 'brew',
              valve: 1,
              pump: 100,
              duration: 20,
              targets: [
                {
                  type: 'volumetric',
                  value: 36,
                },
              ],
              transition: {
                type: 'instant',
                duration: 0,
                adaptive: true,
              },
            },
          ],
        });
        setLoading(false);
      } else if (connected.value) {
        const response = await apiService.request({ tp: 'req:profiles:load', id: params.id });
        if (loadedId.current === params.id) return;
        loadedId.current = params.id;
        setData({
          ...response.profile,
          phases: Array.isArray(response.profile?.phases) ? response.profile.phases : [],
        });
        setLoading(false);
      }
    }
    fetchData().catch(error => console.error('Failed to load profile:', error));
  }, [params.id, setData, connected.value, apiService]);
  const onSave = useCallback(
    async data => {
      setSaving(true);
      setSaveError(null);
      try {
        setData(await saveProfile(apiService, data, newId.current));
      } catch (error) {
        // Keep the form as the user left it and stay on the page
        console.error('Failed to save profile:', error);
        setSaveError(t`The profile was not saved. Your changes are still here, please try again.`);
        return;
      } finally {
        setSaving(false);
      }
      await invalidateProfiles();
      location.route('/profiles');
    },
    [apiService, location, invalidateProfiles, t],
  );
  const onConvert = useCallback(() => {
    setData({
      ...data,
      type: 'pro',
    });
  }, [data, setData]);

  const label = data?.label;

  if (loading) {
    return (
      <div className='flex w-full flex-row items-center justify-center py-16'>
        <Spinner size={8} />
      </div>
    );
  }

  return (
    <>
      <div className='mb-4 flex flex-row items-center gap-2'>
        <h2 className='flex-grow text-2xl font-bold sm:text-3xl'>
          {params.id === 'new' ? t`Create Profile` : t`Edit ${label}`}
        </h2>
        {data?.type === 'standard' && pressureAvailable.value && (
          <button
            onClick={() => onConvert()}
            className='btn'
            title={t`Convert to Pro`}
            aria-label={t`Convert to Pro`}
          >
            <Trans>Convert to Pro</Trans>
          </button>
        )}
      </div>

      {!data?.type && <ProfileTypeSelection onSelect={type => setData({ ...data, type })} />}
      {data?.type === 'standard' && (
        <StandardProfileForm
          data={data}
          onChange={data => setData(data)}
          onSave={onSave}
          saving={saving}
          pressureAvailable={pressureAvailable.value}
        />
      )}
      {data?.type === 'pro' && (
        <ExtendedProfileForm
          data={data}
          onChange={data => setData(data)}
          onSave={onSave}
          saving={saving}
          pressureAvailable={pressureAvailable.value}
        />
      )}
      {saveError && (
        <div role='alert' className='alert alert-error mt-4'>
          {saveError}
        </div>
      )}
    </>
  );
}
