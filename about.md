# CBFBot

Open the pause menu and tap **BOT**.

## Recording with Click Between Frames
1. Install and enable Click Between Frames (leave its Physics Bypass off).
2. Enter a level, pause, **BOT**, type a name, **Record**. The level restarts.
3. Play. In practice mode, inputs made after your last checkpoint are dropped when you die.
4. The macro auto-saves when you finish the level. **Save** saves it earlier.

**Click Between Steps** works the same way: turn it on in the game options and record.

## Playback
Load a macro (**Next** cycles through files, then **Load**), then **Play**.

## Sharing
**Files** opens the Import / Export window.

## Render, speedhack, TPS
**Render** plays the level (with the loaded macro, or with no inputs when **Macro** is off or nothing is loaded, for auto levels) and writes an MP4 with sound (Android only). With audio on, the level plays twice: first for the video (frame by frame, so lag never shows), then at normal speed to record sound, and both end up in one MP4. Encoding uses the built-in FFmpeg.
**Tools** sets speed and TPS (240-2000). TPS bypass is Android only and uses the patch from Eclipse Menu. A macro remembers the TPS it was recorded at.

## Saving, loading, continuing
Macros are named after the level and saved to Download/CBFBot/macros (renders go to Download/CBFBot/renders). Autosave runs when you pause, finish or quit.
**Load** opens the list of saved macros. **Continue** replays the loaded macro up to where you stopped, turns on practice mode, drops a checkpoint, pauses, and keeps recording.
**Record** and **Play** do not restart the level: Record keeps the current attempt, Play starts at your next attempt.

## Extras
Hitbox, Trail, Noclip (with accuracy) and Labels (they show up in renders). **CB Count** (main menu) measures each click of the loaded macro by moving it in time (sub-frame) and replaying the level. A press moves on its own; releases are measured separately (**Count releases**). The frame number is the count of whole 240 Hz frames that fit in the window; the ms value is the exact width.
Window sounds 0f-6f are by Exiled_Shade; windows above 6 frames use 6f.
Every finished count is saved as a session (Download/CBFBot/sessions). **CB Count > Sessions** plays or renders it again. Renders of a counted macro start with an intro card.
Analyze runs in practice mode and measures each click from a checkpoint just before it. If a checkpoint does not reproduce the recording, that click is replayed from the start instead.

Fast only asks a moved click to survive past the next input, Balanced past the one after, Precise the full survive setting. A "-" after a number means the window has a gap. Releases are drawn as diamonds.
