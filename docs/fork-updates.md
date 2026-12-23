# Updates in this fork

The display looks for updates in the releases of `maxhov/gaggimate` by default. It only updates
itself: the controller is never offered or sent firmware, so it keeps the official version it has.

Publish an update from a clean checkout of the commit you want to install:

```bash
scripts/release.sh --release-flags nightly
```

Then choose Update Display in the web UI (Settings > System & Updates).

Update Source on that page can also be set to the official repository. Those are the only two choices: the web UI has no
login, so a free choice would let anyone on the network install any firmware. An official version removes this fork's
changes, including the choice of source, so coming back takes a USB cable.

- `--release-flags` keeps the normal build; without it the script turns on the behaviour of the official nightlies.
- The version comes from `git describe`, so an update needs at least one commit more than the installed version.
- The display only installs a fork version with the same protocol as it has now or as the controller has (`protocol.txt`
  in the release, `PROTOCOL_VERSION` in the code). With another protocol the machine would not heat or brew. After merging
  an official version that raises it, update the controller over USB first.
- Leave the "Build Nightly" workflow off on GitHub. It would replace this release on every push to `master`.
- The controller only gets updates over USB, or from the display once that runs an official version.
