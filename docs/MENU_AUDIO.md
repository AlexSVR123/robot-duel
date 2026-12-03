# Main menu sound

The main menu has three layers of sound: a theme, a hangar ambience and interface sounds. The code is `RobotMenuAudio.h/.cpp`; every sound is a 16-bit PCM `.wav` in `Content/Audio/Menu`, read at runtime with no import step.

## How it plays

- A ticker in `RobotMenuAudio.cpp` watches the local HUD: whether the menu is showing, which page is open, which button is under the pointer and which keys were pressed. The menu code has no calls into it.
- The theme and the ambience are mixed in the game into one stereo stream. The audio device pulls it on its own thread when it needs more, so a slow frame (changing the map in the menu, say) does not make the music stutter, the two theme stems stay locked together to the sample, and the mix follows the page at once.
- The theme fades in over 2.5 s when the menu has been showing for a moment and fades out in 0.6 s when a match starts. It starts from its quiet opening each time.
- Interface sounds are flat one-shots. They also play on the settings screen over a paused match.
- Nothing here is sent to other players, and nothing plays on a dedicated server or with `-nosound`.

## Files

| File | What it is |
| --- | --- |
| `theme_lead.wav` | Stem with the tune on a soft piano (and on the organ in the second half), the bright organ sixteenths of the swell and one held note in the high strings. Full on the home page; turned down and low-passed on the other pages. |
| `theme_bed.wav` | Stem with the organ pedal and chords, the broken-chord figure on a flute stop, a ticking clock and a soft low drum. Plays on every page. Same length as the lead. |
| `theme.wav` | Optional. Used when neither stem exists: one file, same level on every page. |
| `amb_bed.wav` | Looping air bed: rumble, wind, ventilation hum. |
| `amb_<group>_vN.wav` | One-shot events, played at random times, pans and levels. Groups now: `artillery`, `gunfire`, `machine`, `metal`, `radio`, `flyby`, `siren`. |
| `ui_hover.wav`, `ui_step.wav`, `ui_click.wav`, `ui_page.wav`, `ui_back.wav`, `ui_deploy.wav` | Pointer moves to a button or focus moves; a value steps; a button is pressed; a page opens; back; a match starts. |

Any rate and mono or stereo are accepted; 44.1 kHz is used as it is, other rates are resampled when the file is read. Loops must loop cleanly at the file ends.

## Mix by page

`FRobotMenuAudio::PageMix` holds the level of the lead and its low-pass, the bed and the ambience for each page; `FRobotMenuAudio::EventRate` says how much more or less often an event group plays there. The workshop and the hangar bring machinery and metal forward and push the guns back; the online page has more radio; the codex is the quietest.

How loud a group is and how long it waits between plays is the table in `GroupSetup`. A group that is not in the table (a new `amb_thunder_v1.wav`, say) plays with middle values.

## Settings

`Sound volume` is everything. `Music volume` and `Menu ambience volume` sit under it and are saved with the other settings in `GameUserSettings.ini`.

## Replacing the audio

Drop a file with the same name into `Content/Audio/Menu`. For a commissioned or licensed theme:

- Best: two stems of exactly the same length, exported from the same session, as `theme_lead.wav` and `theme_bed.wav`.
- Simplest: delete both stems and add one `theme.wav`.
- Keep the peak of the full mix under about -1 dBFS; the game adds the ambience on top.

More takes of an event are more files: `amb_radio_v5.wav` is picked up by name. Record the source and licence of anything that is not made by the script in `THIRD_PARTY_NOTICES.md`.

## Where the current audio comes from

All of it is rendered by `Tools/Music/make_menu_audio.js` (Node, no packages): oscillators, noise, filters and a reverb written in that file. There are no samples, no recordings and no output of a music-generation service in it. The theme, "Iron Vigil", is a 24-bar piece in D minor at 72 BPM (an 80 s loop) written as note lists in the script. By the owner's request it is quiet background music in the manner of the organ film scores of the 2010s: a pipe organ, a repeating figure, a clock, a soft piano and one slow swell, at about -24 to -18 dBFS RMS. The piano enters in bar 5, about 13 s in. The tune, the figure and the harmony are the project's own; no melody or figure of an existing score is used. The radio voices are a pulse train through moving filters and contain no words.

The script and the piece were written with an AI coding assistant. On Steam that belongs in the content survey as pre-generated AI content (music and sound).

```
node Tools/Music/make_menu_audio.js                  # everything
node Tools/Music/make_menu_audio.js theme            # or: amb, ui
node Tools/Music/make_menu_audio.js --report <dir>   # also a preview mix, levels per bar and a spectrogram
```

The same script gives the same files. Do not run it over a file you replaced by hand.

## Checking

- Test: `UnrealEditor-Cmd.exe RobotDuel.uproject -ExecCmds="Automation RunTests RobotDuel.Audio.Menu; Quit" -unattended -nullrhi -nosteam`.
- In the game: `rd.MenuAudio` logs what is loaded and the current mix; `rd.MenuAudio ui ui_deploy` plays one interface sound.
- With a sound device: `UnrealEditor.exe RobotDuel.uproject -game -windowed -RenderOffscreen -unattended -nosteam -ExecCmds="rd.MenuAudio review quit"` plays the menu at 2% volume for about 20 s, changes the page, starts a match and comes back, and logs `MENU_AUDIO_TEST PASS/FAIL` lines and `MENU_AUDIO_REVIEW_COMPLETE`.
