Makes a track's knobs and parameter menus edit every clip of the track at once. Found in the Actions menu of a sound,
kit, kit row, audio clip or MIDI clip. Off by default.

- With Track Link on, turning a knob or a learned MIDI controller, or editing a parameter, changes the track's shared
  value, which every clip of the track follows. A clip set differently from the others keeps its difference, and its
  automation keeps its shape, moving with the shared value.
- Turning Track Link on or off doesn't change any values.
- Recording automation, and editing automation steps, still changes only the clip being edited.
- A patch cable added with Track Link on is added to every clip of the track.
- A Track Link edit made while the song is saving applies once it's saved, so the song keeps the track's shared values
  as they were when saving began. An edit of one clip's values, e.g. recording automation, applies at once, and is
  saved if that value hasn't been saved yet.
- Track Link is saved with the track in the song.
