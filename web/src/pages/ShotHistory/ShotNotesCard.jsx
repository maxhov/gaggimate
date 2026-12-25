import { useState, useEffect, useContext, useCallback } from 'preact/hooks';
import { FontAwesomeIcon } from '@fortawesome/react-fontawesome';
import { computed } from '@preact/signals';
import { ApiServiceContext, machine } from '../../services/ApiService.js';
import { askBeans } from '../../services/beans.js';
import { ReviewResult } from '../Beans/parts.jsx';
import { rebaseAnalyzerNotes } from '../ShotAnalyzer/services/analyzerNotesMerge.js';
import { Spinner } from '../../components/Spinner.jsx';
import { faEdit } from '@fortawesome/free-solid-svg-icons/faEdit';
import { faSave } from '@fortawesome/free-solid-svg-icons/faSave';
import { Trans, useLingui } from '@lingui/react/macro';

const connected = computed(() => machine.value.connected);

export default function ShotNotesCard({ shot, onNotesUpdate, onNotesLoaded }) {
  const { t } = useLingui();
  const apiService = useContext(ApiServiceContext);

  const [notes, setNotes] = useState({
    id: shot.id,
    rating: 0,
    beanType: '',
    doseIn: '',
    doseOut: '',
    ratio: '',
    grindSetting: '',
    balanceTaste: 'balanced',
    strength: '',
    notes: '',
  });

  const [loading, setLoading] = useState(false);
  const [isEditing, setIsEditing] = useState(false);
  const [initialLoaded, setInitialLoaded] = useState(false);
  const [savedNotes, setSavedNotes] = useState(null);
  const [loadFailed, setLoadFailed] = useState(false);
  const [loadAttempt, setLoadAttempt] = useState(0);

  // Calculate ratio function
  const calculateRatio = useCallback((doseIn, doseOut) => {
    if (doseIn && doseOut && parseFloat(doseIn) > 0 && parseFloat(doseOut) > 0) {
      return (parseFloat(doseOut) / parseFloat(doseIn)).toFixed(2);
    }
    return '';
  }, []);

  // The notes as the machine has them now, with defaults for what is missing
  const fetchNotes = async () => {
    const response = await apiService.request({
      tp: 'req:history:notes:get',
      id: shot.id,
    });
    if (response.error) throw new Error(response.error);

    let loadedNotes = {
      id: shot.id,
      rating: 0,
      beanType: '',
      doseIn: '',
      doseOut: '',
      ratio: '',
      grindSetting: '',
      balanceTaste: 'balanced',
      strength: '',
      notes: '',
    };

    if (response.notes && Object.keys(response.notes).length > 0) {
      // Parse response.notes if it's a string
      let parsedNotes = response.notes;
      if (typeof response.notes === 'string') {
        try {
          parsedNotes = JSON.parse(response.notes);
        } catch (e) {
          console.warn('Failed to parse notes JSON:', e);
          parsedNotes = {};
        }
      }

      // Merge loaded notes with defaults
      loadedNotes = { ...loadedNotes, ...parsedNotes, id: shot.id };
    }

    // Pre-populate doseOut with shot.volume if it's empty and shot.volume exists
    if (!loadedNotes.doseOut && shot.volume) {
      loadedNotes.doseOut = shot.volume.toFixed(1);
    }

    // Calculate ratio from loaded data
    if (loadedNotes.doseIn && loadedNotes.doseOut) {
      loadedNotes.ratio = calculateRatio(loadedNotes.doseIn, loadedNotes.doseOut);
    }
    return loadedNotes;
  };

  // Load notes once per shot; after a lost connection, as soon as it is back
  const isConnected = connected.value;
  useEffect(() => {
    if (initialLoaded || !isConnected) return;
    let cancelled = false;

    const loadNotes = async () => {
      setLoadFailed(false);
      try {
        const loadedNotes = await fetchNotes();
        if (cancelled) return;
        setNotes(loadedNotes);
        setSavedNotes(loadedNotes);
        setInitialLoaded(true);
        // Pass loaded notes to parent
        if (onNotesLoaded) {
          onNotesLoaded(loadedNotes);
        }
      } catch (error) {
        if (cancelled) return;
        // Never show empty notes here: saving those would erase the real ones
        console.error('Failed to load notes:', error);
        setLoadFailed(true);
      }
    };

    loadNotes();
    return () => {
      cancelled = true;
    };
  }, [shot.id, initialLoaded, isConnected, loadAttempt]);

  // Reset if shot changes
  useEffect(() => {
    if (notes.id !== shot.id) {
      setInitialLoaded(false);
      setIsEditing(false);
    }
  }, [shot.id, notes.id]);

  // A shot made with a bag of beans teaches the machine, once, as soon as its taste and strength are known.
  const reviewBeans = async ({ bean, strength, balanceTaste }) => {
    const changed = strength !== savedNotes.strength || balanceTaste !== savedNotes.balanceTaste;
    if (!bean || bean.learned || !strength || !changed) return null;
    const { result } = await askBeans(apiService, 'review', {
      shot: Number(shot.id),
      taste: balanceTaste,
      strength,
    });
    return { learned: ['change', 'revert'].includes(result.outcome) && !result.outdated, result };
  };

  const saveNotes = async () => {
    setLoading(true);
    try {
      // The shot may have been reviewed on the display meanwhile, so only what was edited here changes.
      const merged = rebaseAnalyzerNotes(savedNotes, notes, await fetchNotes());
      const response = await apiService.request({
        tp: 'req:history:notes:save',
        id: shot.id,
        notes: merged,
      });
      if (response?.error) throw new Error(response.error);
      const reviewed = await reviewBeans(merged);
      const saved = reviewed ? { ...merged, bean: { ...merged.bean, ...reviewed } } : merged;
      setNotes(saved);
      setSavedNotes(saved);
      setIsEditing(false);
      if (onNotesUpdate) {
        onNotesUpdate(saved);
      }
    } catch (error) {
      console.error('Failed to save notes:', error);
      alert(t`Could not save the notes. Please try again.`);
    } finally {
      setLoading(false);
    }
  };

  const handleInputChange = (field, value) => {
    setNotes(prev => {
      const newNotes = { ...prev, [field]: value };

      // Only recalculate ratio if we're changing doseIn or doseOut
      if ((field === 'doseIn' || field === 'doseOut') && initialLoaded) {
        const doseIn = field === 'doseIn' ? value : prev.doseIn;
        const doseOut = field === 'doseOut' ? value : prev.doseOut;
        newNotes.ratio = calculateRatio(doseIn, doseOut);
      }

      return newNotes;
    });
  };

  const renderStars = (rating, editable = false) => {
    const stars = [];
    for (let i = 1; i <= 5; i++) {
      stars.push(
        <button
          key={i}
          type='button'
          disabled={!editable}
          onClick={() => editable && handleInputChange('rating', i === rating ? 0 : i)}
          className={`text-lg ${i <= rating ? 'text-yellow-400' : 'text-gray-300'} ${
            editable ? 'cursor-pointer hover:text-yellow-300' : 'cursor-default'
          }`}
        >
          ★
        </button>,
      );
    }
    return stars;
  };

  const getTasteColor = taste => {
    switch (taste) {
      case 'bitter':
        return 'text-orange-600';
      case 'sour':
        return 'text-yellow-600';
      case 'balanced':
        return 'text-green-600';
      default:
        return '';
    }
  };

  const ratioLabel = notes.ratio || '—';
  const strengthLabels = {
    weak: t({ message: 'Weak', context: 'strength of a shot' }),
    balanced: t({ message: 'Good', context: 'strength of a shot' }),
    strong: t({ message: 'Strong', context: 'strength of a shot' }),
  };
  const tasteLabels = { bitter: t`Bitter`, balanced: t`Balanced`, sour: t`Sour` };

  // Don't render until initial load is complete
  if (!initialLoaded) {
    return (
      <div className='mt-6 border-t pt-6'>
        <div className='flex items-center justify-center gap-2 py-8'>
          {loadFailed ? (
            <div role='alert' className='text-error flex items-center gap-2 text-sm'>
              <Trans>Could not load the notes.</Trans>
              <button className='btn btn-sm' onClick={() => setLoadAttempt(n => n + 1)}>
                <Trans>Retry</Trans>
              </button>
            </div>
          ) : (
            <span className='loading loading-spinner loading-md' />
          )}
        </div>
      </div>
    );
  }

  return (
    <div className='border-t-base-content/10 accent mt-6 border-t-2 pt-6'>
      <div className='mb-4 flex items-center justify-between'>
        <h3 className='text-lg font-semibold'>
          <Trans>Shot Notes</Trans>
        </h3>
        {!isEditing ? (
          <button onClick={() => setIsEditing(true)} className='btn btn-sm btn-outline'>
            <FontAwesomeIcon icon={faEdit} />
            <Trans>Edit</Trans>
          </button>
        ) : (
          <div className='flex gap-2'>
            <button
              onClick={() => {
                setNotes(savedNotes);
                setIsEditing(false);
              }}
              className='btn btn-sm btn-ghost'
              disabled={loading}
            >
              <Trans>Cancel</Trans>
            </button>
            <button onClick={saveNotes} className='btn btn-sm btn-primary' disabled={loading}>
              {loading ? (
                <Spinner size={4} />
              ) : (
                <>
                  <FontAwesomeIcon icon={faSave} />
                  <Trans>Save</Trans>
                </>
              )}
            </button>
          </div>
        )}
      </div>

      <div className='grid grid-cols-1 gap-6 md:grid-cols-2 lg:grid-cols-4'>
        {/* Rating */}
        <div className='form-control'>
          <label className='mb-2 block text-sm font-medium'>
            <Trans>Rating</Trans>
          </label>
          <div className='flex gap-1'>{renderStars(notes.rating, isEditing)}</div>
        </div>

        {/* Bean Type */}
        <div className='form-control'>
          <label className='mb-2 block text-sm font-medium'>
            <Trans>Bean Type</Trans>
          </label>
          {isEditing ? (
            <input
              type='text'
              className='input input-bordered w-full'
              value={notes.beanType}
              onChange={e => handleInputChange('beanType', e.target.value)}
              placeholder={t`e.g., Single Origin, Blend`}
            />
          ) : (
            <div className='input input-bordered bg-base-200 w-full cursor-default'>
              {notes.beanType || '—'}
            </div>
          )}
        </div>

        {/* Dose In */}
        <div className='form-control'>
          <label className='mb-2 block text-sm font-medium'>
            <Trans>Dose In (g)</Trans>
          </label>
          {isEditing ? (
            <input
              type='number'
              step='0.1'
              className='input input-bordered w-full'
              value={notes.doseIn}
              onChange={e => handleInputChange('doseIn', e.target.value)}
              placeholder='18.0'
            />
          ) : (
            <div className='input input-bordered bg-base-200 w-full cursor-default'>
              {notes.doseIn || '—'}
            </div>
          )}
        </div>

        {/* Dose Out */}
        <div className='form-control'>
          <label className='mb-2 block text-sm font-medium'>
            <Trans>Dose Out (g)</Trans>
          </label>
          {isEditing ? (
            <input
              type='number'
              step='0.1'
              className='input input-bordered w-full'
              value={notes.doseOut}
              onChange={e => handleInputChange('doseOut', e.target.value)}
              placeholder='36.0'
            />
          ) : (
            <div className='input input-bordered bg-base-200 w-full cursor-default'>
              {notes.doseOut || '—'}
            </div>
          )}
        </div>

        {/* Ratio */}
        <div className='form-control'>
          <label className='mb-2 block text-sm font-medium'>
            <Trans>Ratio (1:{ratioLabel})</Trans>
          </label>
          <div className='input input-bordered bg-base-200 w-full cursor-default'>
            {notes.ratio ? `1:${notes.ratio}` : '—'}
          </div>
        </div>

        {/* Grind Setting */}
        <div className='form-control'>
          <label className='mb-2 block text-sm font-medium'>
            <Trans>Grind Setting</Trans>
          </label>
          {isEditing ? (
            <input
              type='text'
              className='input input-bordered w-full'
              value={notes.grindSetting}
              onChange={e => handleInputChange('grindSetting', e.target.value)}
              placeholder={t`e.g., 2.5, Medium-Fine`}
            />
          ) : (
            <div className='input input-bordered bg-base-200 w-full cursor-default'>
              {notes.grindSetting || '—'}
            </div>
          )}
        </div>

        {/* Balance/Taste */}
        <div className='form-control'>
          <label className='mb-2 block text-sm font-medium'>
            <Trans>Balance/Taste</Trans>
          </label>
          {isEditing ? (
            <select
              className='select select-bordered w-full'
              value={notes.balanceTaste}
              onChange={e => handleInputChange('balanceTaste', e.target.value)}
            >
              <option value='bitter'>{tasteLabels.bitter}</option>
              <option value='balanced'>{tasteLabels.balanced}</option>
              <option value='sour'>{tasteLabels.sour}</option>
            </select>
          ) : (
            <div
              className={`input input-bordered bg-base-200 w-full cursor-default capitalize ${getTasteColor(notes.balanceTaste)}`}
            >
              {tasteLabels[notes.balanceTaste] ?? notes.balanceTaste}
            </div>
          )}
        </div>

        {/* Strength */}
        <div className='form-control'>
          <label className='mb-2 block text-sm font-medium'>
            <Trans>Strength</Trans>
          </label>
          {isEditing ? (
            <select
              className='select select-bordered w-full'
              value={notes.strength}
              onChange={e => handleInputChange('strength', e.target.value)}
            >
              <option value=''>—</option>
              <option value='weak'>{strengthLabels.weak}</option>
              <option value='balanced'>{strengthLabels.balanced}</option>
              <option value='strong'>{strengthLabels.strong}</option>
            </select>
          ) : (
            <div className='input input-bordered bg-base-200 w-full cursor-default'>
              {strengthLabels[notes.strength] ?? '—'}
            </div>
          )}
        </div>
      </div>

      {notes.bean?.result && (
        <p role='status' className='mt-4'>
          <ReviewResult result={notes.bean.result} />
        </p>
      )}

      {/* Notes Text Area - Full Width */}
      <div className='form-control mt-6'>
        <label className='mb-2 block text-sm font-medium'>
          <Trans>Notes</Trans>{' '}
          {isEditing && <span className='text-xs text-gray-500'>({notes.notes.length}/200)</span>}
        </label>
        {isEditing ? (
          <textarea
            className='textarea textarea-bordered w-full'
            rows='4'
            value={notes.notes}
            maxLength={200}
            onChange={e => handleInputChange('notes', e.target.value)}
            placeholder={t`Tasting notes, brewing observations, etc...`}
          />
        ) : (
          <div className='textarea textarea-bordered bg-base-200 min-h-[6rem] w-full cursor-default'>
            {notes.notes || t`No notes added`}
          </div>
        )}
      </div>
    </div>
  );
}
