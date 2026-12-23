# Tri-Smasher v0.1.0

**Neptune Precision AudioWare** · [splitstems.com](https://www.splitstems.com) · [scribesim.co.uk](https://scribesim.co.uk) · [soundcloud.com/nigelneptune](https://soundcloud.com/nigelneptune)

A 3-band loudness maximizer, clipper and tape thrasher. VST3 and Standalone (Windows), VST3 and AU (macOS).

The tape stage is an original Neptune behavioural model *inspired by* how the Empirical Labs EL7x Fatso is documented to behave. It is not a circuit emulation, contains no third-party code or measurements, and isn't affiliated with Empirical Labs or BOOM Library.

## Signal flow

```
in - Input - [ oversampled 1x / 2x / 4x                                          ]
             [ (tape: Pre-Clip)                                                  ]
             [ 3-band split - each band: Push > Density > Clip (Knee) - sum      ]
             [ (tape: Post-Clip, or Parallel from the dry signal)                ]
             [ master clip - Dry/Wet - Delta                                     ]
   - Loudness Match - Output - True Peak Guard / Ceiling - Bypass - out
```

## Controls

| Section | Controls |
|---|---|
| Each band | Push (-12 to +36 dB), Density, Knee (hard clip to warm), Clip (band ceiling), Solo, Mute, Bypass |
| Engine | Input, two crossovers, Character (Smooth, Push, Crush), Oversampling, Link, M/S, Side Push, Low Anchor |
| Tape / Thrasher | On, Route (Pre-Clip, Post-Clip, Parallel), Mode (Tape, Crunch, Thrash, Obliterate), Drive, Warmth (0-7), Comp (Off, Glue, Twenty, Track, Slam), Blend |
| Transport + Modulation | Speed (7.5 / 15 / 30 ips), Iron, Head Bump, Mod Rate, Wow, Pump |
| Output | Master Knee, Dry/Wet, Output, Boost (menu), Ceiling, True Peak Guard, Loudness Match, Delta |

**Density** lifts whatever sits below the clip point, so the body of the sound rises to meet its peaks. **Character** sets how fast it does that.

**Loudness Match** holds the output at the loudness of the input, so A/B and Bypass compare tone, not level. **Delta** plays only what the plugin removes or adds.

**Link** moves Push, Density, Knee or Clip on all three bands together and keeps their offsets.

**M/S** processes Mid and Side separately in the mid and high bands. **Low Anchor** folds the low band to mono.

**Typed values.** Double-click any readout. `3` = 3 dB, `2.5k` = 2500 Hz, `thrash` picks a mode. Mod Rate also takes `1/28`, `1/8T`, `2 bars`, `2 Hz` or `500 ms`. Enter sets it, Esc cancels, and the keyboard goes straight back to the DAW.

**Right-click** a control for MIDI Learn, lock and reset. Right-click the panel for boost, UI scale, skins, presets, A/B, monitor power and About.

**Monitor power.** The sausage scope and the tape deck each have a real PWR switch that stops the timer and all drawing. The scope's switch also stops the audio thread from recording for it. The sound never changes.

**Loudness War skin.** Hazard tape, slogans, and a lamp that lights after three seconds pinned to the ceiling.

## Good to know

- **Latency** at 48 kHz, reported exactly to the host:

  | Oversampling | Guard off | Guard on |
  |---|---|---|
  | Eco 1x | 0 | 79 samples |
  | 2x (default) | 63 | 142 samples |
  | 4x | 71 | 150 samples |

  The Guard's 1.5 ms look-ahead scales with the sample rate; the oversampling figures don't.
- The crossover is a 24 dB/oct Linkwitz-Riley: its bands sum perfectly flat in level, with phase rotation around the crossover points. Dry, parallel and Delta paths get the same rotation, so blending doesn't hollow the sound out. Only Bypass is the untouched original. There is no linear-phase mode in this version.
- Changing oversampling, route, tape mode, speed, comp, M/S or the Guard mutes the output for a few milliseconds instead of clicking.
- `1/N` always means a whole note divided by N: `1/28` is 71.43 ms at 120 BPM. Only the *bars* divisions follow the time signature.
- LUFS readings use the standard K-weighting with a sliding window. They are for level matching, not for certified delivery measurements.
- The internal tempo is used only when the host doesn't provide one.

## Build

CMake 3.22+ and Visual Studio 2022 **with a Windows 10/11 SDK**, or Xcode 14+. JUCE 8.0.4 is downloaded automatically. Use a short folder path on Windows.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
```

Every push builds and tests on GitHub Actions; see [docs/PACKAGING.md](docs/PACKAGING.md).

## Layout

```
Source/
  Parameters.*        parameter IDs, ranges, division parsing (IDs are permanent)
  PluginProcessor.*   host sync, latency, MIDI Learn, A/B, state
  PluginEditor.*      panel, menus, Link, scaling
  Presets.*           Init + 12 factory presets
  dsp/                SmashEngine and its parts (no JUCE)
  gui/                InlineValueEditor, Skins, Widgets, About (shared suite code),
                      Instruments, Monitors, Slogans
Tests/                engine tests and whole-plugin tests
```
