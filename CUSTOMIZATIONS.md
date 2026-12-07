# CUSTOMIZATIONS.md

Har custom feature: kya kiya, kaunsi files badli/judi, aur kyun.
(Naya code jitna ho sake nayi files me; purani Explorer++ files me chhote badlaav.)

## Build
- **`.github/workflows/custom-build.yml`** (nayi file): sirf Release x64 build, artifact upload, `v*` tag par GitHub Release. Upstream ki `build.yml` ko chheda nahi.

## V1
### Settings exe ke saath (registry nahi)
- `Explorer++/Explorer++/App.h`: `m_saveLocation` default `Registry` -> `ConfigFile`. Settings `config.xml` me (exe ke saath), file na ho to save par ban jaati hai.

### Default view = Details
- `Explorer++/Explorer++/ShellBrowser/FolderSettings.h`: `FolderSettings::viewMode` default `Icons` -> `Details`.

### Poori row select + gridlines off
- `Explorer++/Explorer++/Config.h`: `useFullRowSelect` default `false` -> `true`.
- `Explorer++/Explorer++/ShellBrowser/FolderSettings.h`: `showGridlines` default `true` -> `false`.
