import { computed, effect, signal } from '@preact/signals';
import { useCallback, useContext, useEffect, useState } from 'preact/hooks';
import { ApiServiceContext, machine } from './ApiService.js';

/** The bags of beans as the machine keeps them: { version, beans, active, last, pending, askReviews, grinder }; null until loaded. */
export const beansState = signal(null);

const connected = computed(() => machine.value.connected);
const machineVersion = computed(() => machine.value.status.beansVersion);

// The number starts over when the machine restarts, which may happen while no page shows the beans.
effect(() => {
  if (connected.value) return;
  const known = beansState.peek();
  if (known) beansState.value = { ...known, version: null };
});

/** Sends a request about beans. Every answer, also a refusal, carries the new state. */
export async function askBeans(apiService, name, values = {}) {
  const answer = await apiService.request({ tp: `req:beans:${name}`, ...values });
  const { version, beans, active, last, pending, askReviews, grinder, error } = answer;
  beansState.value = { version, beans, active, last, pending, askReviews, grinder };
  if (error) throw new Error(error);
  return answer;
}

/** Loads the beans, and again whenever something changed on the machine or on another page. */
export function useBeans() {
  const apiService = useContext(ApiServiceContext);
  const online = connected.value;
  const wanted = machineVersion.value;
  const [attempt, setAttempt] = useState(0);
  useEffect(() => {
    let retry;
    if (online && wanted !== undefined && beansState.value?.version !== wanted) {
      askBeans(apiService, 'list').catch(error => {
        console.error('Failed to load beans:', error);
        retry = setTimeout(() => setAttempt(count => count + 1), 2000);
      });
    }
    return () => clearTimeout(retry);
  }, [apiService, online, wanted, attempt]);
  const ask = useCallback((name, values) => askBeans(apiService, name, values), [apiService]);
  return { state: beansState.value, ask };
}
