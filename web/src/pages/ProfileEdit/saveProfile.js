import uuidv4 from '../../utils/uuid.js';

// The shot log cuts ids off after 31 characters; the machine itself also makes ids of 10.
export const newProfileId = () => uuidv4().replaceAll('-', '').slice(0, 10);

// A new profile gets its id here and not from the machine: when the reply is lost, saving again with the same newId
// replaces the profile instead of adding a second one. Returns the profile as the machine stored it.
export async function saveProfile(apiService, data, newId) {
  const id = data.id || newId;
  const response = await apiService.request({ tp: 'req:profiles:save', profile: { ...data, id } });
  if (response?.error) throw new Error(response.error);
  // The machine only makes a new profile a favorite when it picks the id itself.
  if (!data.id) await apiService.request({ tp: 'req:profiles:favorite', id });
  return response.profile;
}
