# SylenPaws Essentials

Tools for the Geometry Dash level editor.

Open the editor and press the button with the hammer to see them all.

## BPM bar

Shows the song's bars and beats along the level. Open **BPM** in the tools window, then type the BPM, press **Detect**, or tap along while the song plays. Press **Play** to hear a click on every beat. Detecting is a good guess, not a promise: if it's twice as fast or slow as it should be, press **Half** or **Double**. Songs that change speed only fit one BPM at a time. The ruler is only drawn in the editor and never added to the level.

## Effect presets

Pick an effect, adjust it, and press **Place**. The triggers appear in the middle of your screen, timed to your song's BPM.

Press **+ Save selected** to turn the triggers you've selected into your own preset.

## Bookmarks

Save the spot you're looking at and jump back to it later. Press **Alt+B** to add one, and **Alt+.** or **Alt+,** to move between them. You can change the keys in the settings. Bookmarks are kept on your computer, not in the level.

## Notes

Press **Alt+N** to pin a note where your mouse is. Click its yellow pin to change it, tick it off or delete it. The tools window has all of them in one list. Notes are kept on your computer, not in the level.

## Level checker

Looks for likely mistakes: triggers that point at an empty group, triggers that can never run, triggers that clash, spawn loops without a delay and exact copies in the same place. Click one to go there and select it. It never changes anything by itself, and some of what it finds can be on purpose.

## Lag map

Colors the bar at the top of the editor: green is light, red is heavy. It counts the objects that would be on screen at that spot, where they are in the editor. Triggers aren't counted, and neither are objects that move there later.

## Trigger preview

Two buttons next to the music button. The first plays your triggers along with the music. The second turns camera and screen effects on or off in the preview.

The preview runs on a hidden copy of your level, so your real objects are never moved or changed. Touch and collision triggers, and triggers that follow the player, can't be previewed because there's no player. Platformer levels aren't supported.

## Visual fixes

Fixes a few color bugs in the game. Recolored orbs and pads no longer flash their original color when you use them. This only changes how things look, and you can turn it off in the settings.

The code for this mod was written with AI (Claude).
