import test from 'node:test';
import assert from 'node:assert/strict';
import { placeCodes } from '../../frontend/js/placecodes.js';

test('place codes are short, readable and unique', () => {
  const codes = placeCodes([
    { id: 'N01', type: 'Hospital', name: 'Sandeman Provincial (Civil) Hospital' },
    { id: 'N02', type: 'Hospital', name: 'Bolan Medical Complex Hospital' },
    { id: 'N06', type: 'AmbulanceBase', name: 'Ambulance Base A' },
    { id: 'N08', type: 'AmbulanceBase', name: 'Ambulance base C (near CMH)' },
    { id: 'N11', type: 'PickupArea', name: 'Pani Taqseem Chowk' },
    { id: 'N13', type: 'PickupArea', name: 'Shuhada-e-Ziarat Chowk' },
    { id: 'N14', type: 'PickupArea', name: 'Choori Galli / Shahlimar Market entrance' },
    { id: 'N20', type: 'PickupArea', name: 'Pani Taqseem Chowk' }
  ]);
  assert.deepEqual([...codes.values()], ['H1', 'H2', 'BA', 'BC', 'PTC', 'SZC', 'CGSM', 'PTC2']);
});
