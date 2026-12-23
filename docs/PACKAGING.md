# Release packaging

## Identity (permanent)

| | |
|---|---|
| Product / vendor | Tri-Smasher / Neptune Precision AudioWare |
| Manufacturer / plugin code | `Nptn` / `TrSm` |
| AU type | `aumf` (effect with MIDI input, as SynchroDoppler 5050) |
| Bundle ID | `com.neptuneprecision.trismasher` |
| State tag | `TRISMASHER`, `stateVersion="1"` |
| User presets | `Documents/Neptune Tri-Smasher/User Presets/*.trismasher` |

## Rules for future versions

1. Never rename, reorder or re-range a parameter ID. Append new ones with a higher version hint.
2. Never add entries to an existing choice list, including the division list: it shifts recorded automation. Add a new parameter instead.
3. Append skins and factory presets at the end; their index is saved.
4. If the meaning of saved data changes, raise `kStateVersion` and migrate in `setStateInformation`.

## Releasing

1. Update the version in `CMakeLists.txt` and `kVersion` in `Source/Parameters.h`, and the changelog.
2. Push to `main` and wait for a green run. It runs both test programs, pluginval at strictness 8 and `auval -strict`.
3. Look at the skin and About pictures in the run's **reports** download.
4. Tag it, for example `v0.1.0`. Each platform is attached as soon as its own checks pass:
   - `Tri-Smasher-v0.1.0-Windows-VST3.zip` (VST3 folder, standalone .exe, docs)
   - `Tri-Smasher-v0.1.0-macOS-AU-VST3.zip` (universal AU and VST3, docs)

## Before a public release

- **Windows:** the build is unsigned, so SmartScreen may warn. Signing needs a code-signing certificate.
- **macOS:** the download isn't notarized. That needs an Apple Developer ID.
- **JUCE:** check that your JUCE licence covers how you distribute it.
- **DAW check:** automation recall, A/B, typing a value and then using the DAW's own shortcuts, and MIDI Learn.

## AU notes

- The component registers as `aumf TrSm Nptn`. Logic lists it under MIDI-controlled effects as well as audio effects; this type is what lets MIDI Learn receive controllers.
- Validate locally with `auval -strict -v aumf TrSm Nptn`. If a new build isn't picked up, run `killall -9 AudioComponentRegistrar` and rescan.
- The build is universal (Apple Silicon and Intel), macOS 11 or later.
- To sign and notarize: `codesign --deep --force --options runtime --timestamp -s "Developer ID Application: ..."` on the .component and .vst3, zip them, `xcrun notarytool submit --wait`, then `xcrun stapler staple` each bundle.
- Latency can change while running (oversampling, True Peak Guard). Some hosts only realign on the next play, so choose the quality before a mixdown.
