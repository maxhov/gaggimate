import PropTypes from 'prop-types';
import { useEffect } from 'preact/hooks';
import { FontAwesomeIcon } from '@fortawesome/react-fontawesome';
import { faTint } from '@fortawesome/free-solid-svg-icons/faTint';
import { Trans, useLingui } from '@lingui/react/macro';

// A flush with a fixed length starts on a click, so scrolling past the button cannot start it.
// A hold-to-flush (flush duration 0) runs until the pointer or key is released.
// After steaming the machine makes the flush long enough to cool the boiler; the button then says so.
export function FlushButton({
  className,
  holdToFlush,
  isFlushing,
  flushCools,
  startFlush,
  stopFlush,
}) {
  const { t } = useLingui();
  // The release is caught on the window so it still arrives when the pointer left the button.
  useEffect(() => {
    if (!isFlushing || !holdToFlush) return undefined;
    window.addEventListener('pointerup', stopFlush);
    window.addEventListener('pointercancel', stopFlush);
    return () => {
      window.removeEventListener('pointerup', stopFlush);
      window.removeEventListener('pointercancel', stopFlush);
    };
  }, [holdToFlush, isFlushing, stopFlush]);

  const onKeyDown = e => {
    if ((e.key === 'Enter' || e.key === ' ') && !e.repeat) {
      e.preventDefault();
      startFlush();
    }
  };
  const onKeyUp = e => {
    if (e.key === 'Enter' || e.key === ' ') stopFlush();
  };
  const handlers = holdToFlush
    ? { onPointerDown: startFlush, onKeyDown, onKeyUp }
    : { onClick: startFlush };
  return (
    <button
      type='button'
      className={`${className} ${isFlushing ? 'btn-active' : ''}`}
      {...handlers}
      aria-pressed={isFlushing}
      aria-label={flushCools ? t`Cool the boiler with a flush` : t`Flush water`}
    >
      <FontAwesomeIcon icon={faTint} />{' '}
      {flushCools ? (
        <Trans context='action'>Cool down</Trans>
      ) : (
        <Trans context='action'>Flush</Trans>
      )}
    </button>
  );
}

FlushButton.propTypes = {
  className: PropTypes.string.isRequired,
  holdToFlush: PropTypes.bool.isRequired,
  isFlushing: PropTypes.bool.isRequired,
  flushCools: PropTypes.bool,
  startFlush: PropTypes.func.isRequired,
  stopFlush: PropTypes.func.isRequired,
};
