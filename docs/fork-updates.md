# Updates in this fork

The display looks for updates in the releases of `maxhov/gaggimate`, not in the official repository. It only updates
itself: the controller is never offered or sent firmware, so it keeps the official version it has.

Publish an update from a clean checkout of the commit you want to install:

```bash
scripts/release.sh --release-flags nightly
```

Then set the update channel to nightly in the web UI (Settings > System & Updates) and choose Update Display.

- `--release-flags` keeps the normal build; without it the script turns on the behaviour of the official nightlies.
- The version comes from `git describe`, so an update needs at least one commit more than the installed version.
- Leave the "Build Nightly" workflow off on GitHub. It would replace this release on every push to `master`.
- Official changes, for the controller too, only arrive by merging them here or flashing over USB.
