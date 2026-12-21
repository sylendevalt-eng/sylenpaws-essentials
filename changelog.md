# v0.7.2
- The floor and ceiling lines of gamemode portals are now drawn in front of all objects. Can be turned off in the mod's settings

# v0.7.1
- Fixed the trigger preview loading the level over and over without ever starting
- The trigger preview does a lot less work in big levels, mostly with Area triggers
- Turning the preview on while the music is already playing now works
- The preview now says when it can't start, and turning it off and on tries again

# v0.7.0
- Cascade: cut the selected objects into pieces that fade, move, turn or grow one after the other
- Structures can come in and go out again. Each has its own movement, timing and easing
- Level checker: copies now also have to be exactly the same size on the screen, and it says when something different is in the same spot

# v0.6.0
- Moving structures: make a group of objects slide, turn or grow when it enters or leaves the screen, or on a bar. With random values, presets and a preview
- Symmetry mode: what you place, move, turn or delete on one side also happens on the other
- Path: click a curve in the level and spread the selected objects along it
- Fixed the Appear and Disappear effects only moving a third of the distance you picked. Ones you already placed stay as they are

# v0.5.0
- BPM bar: a ruler with the song's bars and beats along the level. Type the BPM, detect it from the song, or tap along
- A window that shows the song's wave and plays it with clicks, to check that the beats line up
- The BPM is now remembered per song, and effects use the same one

# v0.4.0
- Notes: pin sticky notes in the level with Alt+N and tick them off as a to-do list
- Level checker: finds triggers with empty groups, triggers that never run, clashing triggers, endless spawn loops and stacked copies

# v0.3.0
- New tools window behind one button. Effect presets moved in there
- Bookmarks: save spots in a level and jump back to them, from the window or with Alt+B, Alt+. and Alt+,
- Lag map: colors the bar at the top of the editor by how many objects would be on screen
- A map of the whole level. Click it to go there

# v0.2.7
- Fixed a game bug where recolored orbs and pads flash their original color when you use them
- Sparkles on recolored orbs and pads now match their color
- Fixed a rare game bug where two different HSV settings gave objects the same color. Save the level again to apply it
- All three can be turned off in the mod settings

# v0.2.6
- The song now waits while the preview gets ready, instead of running ahead
- Time Warp triggers no longer change the speed of the editor during a preview
- Starting a preview no longer turns off reverb or stops sound effects
- Music still plays if the preview cannot load a level

# v0.2.5
- Objects that pulse to the music now pulse in the preview
- Background, ground and middleground now follow their triggers, with camera effects on or off
- Objects that stick to the screen no longer disappear

# v0.2.4
- Fixed Area triggers making objects twitch or end up in the wrong place in the preview
- Area and Follow triggers now use the level camera instead of where you are looking
- Every preview is now written to a log file. Open the folder from the mod settings page

# v0.2.3
- Fixed a crash when previewing levels with D, J, S, H or F blocks while Tinker is installed

# v0.2.2
- Objects that nothing moves now show up in the trigger preview too
- Animate triggers, monsters and particles now play in the preview

# v0.2.1
- Fixed the trigger preview standing still when bot or menu mods are installed

# v0.2.0
- New: trigger preview. See your triggers play along with the music, without your real objects moving

# v0.1.0
- First version: 7 effect presets, plus your own
