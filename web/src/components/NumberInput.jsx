import PropTypes from 'prop-types';
import { useState } from 'preact/hooks';
import { shownNumber } from '../utils/numberInput.js';

/** A number field that keeps the text as typed. `onChange` gets the number, or NaN when the field is emptied. */
export function NumberInput({ value, onChange, ...props }) {
  const [text, setText] = useState(null);
  const [unfinished, setUnfinished] = useState(false); // not a number yet, like "2."
  return (
    <input
      step='any'
      {...props}
      type='number'
      value={unfinished ? undefined : shownNumber(text, value)} // undefined leaves the field alone
      onChange={e => {
        const input = e.currentTarget;
        setUnfinished(input.validity.badInput);
        if (input.validity.badInput) return;
        setText(input.value);
        onChange(Number.parseFloat(input.value));
      }}
    />
  );
}

NumberInput.propTypes = {
  value: PropTypes.number,
  onChange: PropTypes.func.isRequired,
};
