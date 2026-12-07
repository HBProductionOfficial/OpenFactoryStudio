# Changelog

What changed in each version.

## Version 1.2.0 (7 December 2026)

### Highlights

- Ikemen GO characters open as Ikemen GO projects, ZSS state files included. The code editors, the checker, the emulator and the debugger all work with them, and F12 on an Ikemen GO stage's model line shows the 3D model.
- Ctrl+click almost any word in the code to read its documentation, or hover over it.
- The command palette (Ctrl+Shift+K) finds any menu command as you type, and Go to (Ctrl+Shift+G) finds any state, animation, sound, sprite or file of the project. Search help (Shift+F1) searches the documentation, and Options has a search box for its settings.
- F12 jumps to the state, animation or sound a number points to;
Shift+F12 shows everywhere it's used;
Shift+F6 gives a state a new number everywhere at once;
Ctrl+F2 bookmarks a line.
- Colors in the code get a small color box you can click to pick a new color. A typo gets a "Did you mean" suggestion, and the checker warns about states, animations and sounds the project doesn't have.
- Tools > Optimize project finds what a character or stage doesn't use and what could take less space, and shows each change before making it.
- Run in engine can copy a missing character or stage into the engine, and warns you about files the engine won't find. Debug > Start on Engine now works with M.U.G.E.N 1.0, 1.1 beta 1 and Ikemen GO.
- Help > Check updates can now install the new version and restart.
- New Aero theme and a new pixelart icon.

### Added

#### Documentation

- Ctrl+click in the code editors opens Elecbyte's documentation, from the docs folder of your M.U.G.E.N or of an engine in your run configurations. Controller and [Statedef] parameters open it too, scrolled to that parameter. You can follow links, and Backspace goes back. Without a docs folder, the program's own reference opens like before.
- Ctrl+click works on almost every word. A key in a .def, CNS, CMD, stage or select file opens its section's page at that key, and a section header opens the page itself. A value opens its key, a word in an expression opens its trigger, and a constant opens its key.
Example: the S in type = S opens [Statedef] type, the S in StateType = S opens StateType, and const(velocity.walk.fwd.x) opens the walk.fwd key of [Velocity].
- In animation files, every box line and every field of a frame has its own entry. Ctrl+click on a frame's sprite numbers opens that sprite in the Sprites editor, and Find references lists the frames that use it. ZSS keywords have entries too, and so do redirections, in CNS and ZSS.
Example: if, let and call, or root and helper.
- The program's own reference now covers [Statedef], the keys every controller has, constants, the command file, the character's .def, stages, screenpacks, fight screens, storyboards, fonts and select files. The index of the M.U.G.E.N reference lists the new pages by type of file.
- The stage pages give the value M.U.G.E.N 1.0 and 1.1 use when a camera, floor or scale key is missing, which Elecbyte's docs mostly leave out. They also mark the [PlayerInfo] and [Bound] keys a stage won't load without, and say that a missing autoturn counts as 0.
- Hold Ctrl over a word that has documentation and it's underlined like a link.
- Hover over a word to see the first sentence of its documentation (not on numbers). Options > Code > Descriptions on hover turns this off.
- Shift+F1 opens Search help, a list of every name in the documentation, starting at the word under the text cursor. The documentation window has the same search box at the top.

#### Navigation

- F12 or Ctrl+click on a value jumps to what it points to. A state number opens its [Statedef] in whatever state file has it, the common states included. An animation number opens the Animations editor at that action, a sound number the Sounds editor at that sound, a command name its [Command], and a stage's sprite number the Sprites editor.
Example: value = 200 in a ChangeState opens [Statedef 200] and SelfState and HitDef's p2stateno work the same way.
- View > Back (Alt+Left) and Forward (Alt+Right) move between the places you jumped to.
- Shift+F12 lists every place in the project that uses a state, animation, sound or command, in the Advanced Search tab. Ctrl+click on a [Statedef] number does the same.
- Go to and Find references are in the code editor's right-click menu, with Search help. They and the checker also follow [Data] sparkno, SuperPause's anim and sound, a stage's BGCtrl with type = Anim, and Ikemen GO's ModifyHitDef, ModifyReversalDef, ModifyProjectile, TagIn, TagOut and RemapSprite.
- Hovering over a reference shows what it is: the comment above a state, the keys of a command, the first sprite of an animation or the length of a sound.
Example: hovering over value = 200 shows the ; Light punch comment above [Statedef 200].
- Shift+F6 on a state number gives the state a new number, in its [Statedef] and everywhere the project uses it. You see the list of places first, and one undo in each file puts it back.
- Ctrl+F2 bookmarks the current line in a code editor, and F2 and Shift+F2 jump to the next and previous bookmark.
- View > Command palette (Ctrl+Shift+K) finds any menu command as you type part of its name, and shows its shortcut.
- View > Go to (Ctrl+Shift+G) jumps to any state, animation, sound, sprite or file of the project as you type part of its name.
- You can change all these shortcuts in Options > Interface.

#### Writing code

- Colors in the code get a small color box at the end of the line.
Example: EnvColor's value, PalFX's add and mul, or a stage's shadow color.
Click the box to pick another color, and the program writes the new numbers for you. Options > Code > Color swatches turns them off.
- From the second letter of a new line, completion lists the parameters the section can still take, and shows the first sentence of the selected one's description.
- The checker warns when the code uses a state, animation, sound, sprite or command the project doesn't have. A controller whose triggers check first gets no warning.
Example: a ChangeAnim to 200 with trigger1 = SelfAnimExist(200).
- A typo in a controller, trigger, parameter or keyword gets a suggestion, which the right-click menu of the code editor or of the Issues panel puts in.
Example: Tiem gets "Did you mean Time?".

#### Options and panels

- Options has a search box. Type part of a setting's name and pick it from the list to go there.
- Hovering over a field in the editor panels tells you what it's for.

#### Look

- New Aero theme: in the style of Windows from 2007 to 2012. It has its own code colors. Pick it in the window that opens the first time, or in Options > Interface.

#### Cleaning up

- Sprites > Link identical sprites finds sprites that store the same picture and makes them share it, so the SFF stores it only once. You see each group first, with every sprite's axis and palette and the differences marked, and you can untick groups to leave them alone. Every sprite keeps its group, number, axis and palette. In SFF v1 only sprites with the same palette can share.
- Tools > Optimize project goes through a character or stage and lists what can be removed and what can take less space, sorted into sprites, animations, sounds, palettes, code and files. Each check shows how many items it found and how much you'd save, in bytes or lines.
- The list has sprites, animations, sounds and palettes that nothing uses, states nothing goes to, controllers that can never run, commands no state checks, and animations and code left commented out.
Example: a controller with triggerall = 0.
Removing an unused animation removes every copy of its number, and can also remove the sprites only it uses. A sprite that two unused animations share goes when both go.
- A sprite, animation, sound or [Statedef] number used more than once is listed too, since the engine only ever finds the first one. You choose which copy to keep, and the number stays the same, so the code and the animations find it. A kept sprite can take the axis and palette of the one the engine showed, so it looks the same in the game. In SFF v1 the first sprite always stays, because it holds the palette for the others.
- Sounds with the same data and animations with the same frames under different numbers can become one. You pick the number to keep, and the program changes the character's code to use it. When the code can't be changed for a copy, the copy stays and the list tells you why: the code works the number out, a file outside the character or another character plays it, Ikemen GO's animplayerno plays it, or the engine plays it on its own.
Example: value = 5, random%5 in a PlaySnd, or a number kept in a variable.
An animation the code checks for keeps its number, since merging it would change what the code does.
Example: a trigger with anim = 210, PrevAnim = 210 or anim >= 3000.
- To save space, it also does what Link identical sprites does, cuts the transparent border off a sprite without moving it on screen, merges palettes with the same colors, turns a stereo sound with two identical channels into mono, and gives frames in a row with the same boxes one default block. Portraits in group 9000 keep their borders, because screenpacks show them as they are.
- Next to the list you see every copy of the selected item the way its editor shows it: the sprite with its axis, the animation playing with its boxes, the sound's waveform with play and stop buttons, the palette grid, or the code. Show code switches an animation to its code. What differs from the first copy is written in bold.
Example: another picture, axis or palette.
Changed lines are marked in the code, and a change to the code shows the code before and after.
- The Reason column and the top of the pane say why an item is listed. The Change column says what ticking it will do, since not every change deletes something: some merge numbers, cut a border or make a sound mono. The line at the bottom, and the question before Apply checked, sum up what the ticked items do.
- What the engine uses by itself is never listed, and Always kept, at the top of the window, shows all of it.
Example: sprite 0,0, the portraits, animations 0 to 199, sound 11,0, states below 200 and the character's colors in palette group 1.
- Numbers the code works out are followed. ifelse and cond count both results, a comparison is 0 or 1, random%5 is 0 to 4, StateNo is the number of its own state, and var(42) counts every value the code puts in it with :=, VarSet, VarRandom or VarRangeSet. A sound played as 3, random%5 keeps all of group 3. Anim + 10 counts 10 more than every animation the character plays, and StateNo + 1 in a state that always runs counts one more than every state the character goes to. Palettes that RemapPal or a remappal parameter switches to count as used, and no sprite is moved onto them.
- When a number can't be followed, a warning says that unused items of that kind may still be used and shows where the number is worked out. Those items aren't ticked with the rest, so you tick them one by one after a look.
Example: anim * 2, or a variable the code counts with.
- For a character in a game's chars folder, what the other characters there use on it counts as used: the sprites their throws show with ChangeAnim2, and the animations, states and commands of their custom states. Custom states are followed through ChangeState until they reach a state every character has.
Example: a curse that walks the opponent through three states and then to state 0.
Files in the character's folder that no .def uses are only listed, and Show in folder opens their folder.
Example: an old copy of a state file.
- Right-click > Always keep takes an unused sprite, animation, sound or state off the list for that character, for things a character outside the game folder uses on it.
Example: the animations of a throw.
It counts as used from then on, so the sprites of a kept animation stay too. Kept items show under Kept by you in their area, and Stop keeping puts them back on the list.
- Double-click an item to open it in its editor. Ticking an area or a check ticks everything under it, and Apply checked makes the changes with one undo step in each file. If a file changed since the search, nothing changes and the list is made again.
- The window can be maximized, and the columns share its width so the Reason column always shows. Hover over a cut-off item or change to read all of it.
- The search runs in the background, so the program doesn't freeze. A small window shows what it's doing and has a Cancel button. Opening the list again is quick, because only the files that changed are read again, and Find again starts a new search.

#### Ikemen GO

- Ikemen GO is a project version of its own. A character opens as one when its [Info] section has `ikemenversion` or it has ZSS state files, whatever its mugenversion says.
- The code editors know what Ikemen GO adds to M.U.G.E.N: 73 state controllers, 141 triggers, new parameters for the old controllers, and new keys in character, constants, command and stage files. Ikemen GO projects get them highlighted and completed, and in a M.U.G.E.N project the checker points out names only Ikemen GO has.
- Ctrl+click on one of these names opens its page from the Ikemen GO wiki. The program downloads the page from GitHub the first time and gets a fresh copy once the saved one is a week old.
- The new redirections work in Ikemen GO projects, and Helper and Target can take an index after the ID.
Example: Player(2) and StateOwner.
- Commands in Ikemen GO projects can use the extra keys (the d, w and m buttons and the L, R and N directions), `|` between keys, the `*` prefix and an empty command.
- The checker and completion know Ikemen GO's keys for screenpacks, lifebars, select files and storyboards, and the type of value each one takes.
- Characters can use their own constants in Const(...), from their [Constants] section or from the engine's data/common.const.
- Project > New > Empty project can make an Ikemen GO character, with `ikemenversion = 1.0`, the d and w buttons in the commands and a [Constants] section. Lua scripts can make one too, with `"ikemen"` as the third argument of `FF.emptyProject`.
- Run configurations have Ikemen GO presets, which use -p1 and -p2 for the players and -s for the stage. Picking an Ikemen GO program as the executable switches to them.
- With Ikemen GO, Debug > Start on Engine puts a small Lua mod in the engine's external/mods folder while you debug, and removes it when the engine closes. A breakpoint stops the game when the character or one of its helpers enters the breakpoint's state, and the Debug panel shows every player and helper with their values and variables. ESC doesn't open the pause menu, same as in a quick match without the debugger.
- The emulator runs Ikemen GO characters, ZSS states included. It follows Ikemen GO's rules for if and else, switch, for and while loops, let, functions, persistent and ignorehitpause. In an Ikemen GO folder it uses the engine's common states, functions and constants, and for a character outside one it takes them from the folder of an Ikemen GO run configuration. It supports maps (MapSet, MapAdd, Map and map(name) := value) and the MugenVersion, Float and AILevelF triggers, and skips the other additions.
- For a character inside an Ikemen GO folder, Go to and the warnings also look at what the engine loads for every character: common1.cns.zss, the common commands, animations and constants, and the state files listed in save/config.ini.
- ZSS state files get their own highlighting and an outline of their [StateDef] and [Function] headers with the controllers under them. Completion, Ctrl+click documentation, Go to, Find references and color boxes work in them, and Go to on `call` opens the [Function]. Toggle comment uses `#`, controller templates go in written the ZSS way, and Format code indents ZSS by its braces.
- The checker finds unknown controllers and parameters in ZSS, and gives its conditions, assignments, let values, loop headers and switch cases the same checks as CNS triggers, at their place in the ZSS text. A `$variable` that no let declares gets a warning.
- The Animations editor reads Ikemen GO's Copy Action and the SS, SA and SAS transparencies, and saves them back unchanged. An action that copies another one shows that action's frames, and you edit them in the action it copies.
- Values that Ikemen GO reads differently from M.U.G.E.N are checked its way in Ikemen GO projects, and the M.U.G.E.N way in M.U.G.E.N projects.
Example: positions with a Z part, and the extra AssertSpecial flags.
- A character with an ikemenversion above 1.0 can use what Ikemen GO's development builds added. For 1.0 or lower, the checker points out names only newer builds have.
- Lua scripts, shaders (.frag, .vert, .glsl) and move lists (movelist.dat) open as single files with their own highlighting, and so do ZSS and .const files.
- F12 on the model line of a stage shows the 3D model.
Example: model = stage.glb in [BGdef].
It first shows the model the way the engine's camera sees it at the start of a round, with the [Model] offset and scale and the camera's fov, and you can turn it around with the mouse. glTF and GLB files work, but animations don't play.
- `tools/ikemen_syntax.py` rebuilds the list of Ikemen GO additions (`data/engines/mugen/syntax-ikemen.xml`) from Ikemen GO's source and wiki, so it can follow new Ikemen GO releases.

#### Updates

- Help > Check updates can now install a new version. The installed program runs the new setup, the portable one swaps in the new files, and the Linux AppImage replaces itself. Every download is checked against the release's checksum list before anything changes, and then the program restarts into the new version. If you built it from source, you still get a link to the download page.

#### Running in the engine

- Run in engine puts the project in the right place on the command line, whatever the run configuration says. A character plays as player 1 unless the parameters already place it, a stage goes after -s and a screenpack after -r, so one configuration works for both characters and stages.
Example: with %0 kfm, a character plays against Kung Fu Man, and a stage loads as the stage with Kung Fu Man as one fighter while you pick the other.
Before, Run in engine passed a stage as a character, and M.U.G.E.N stopped with "Cannot find character".
- If the command line names a character the engine doesn't have, a small window asks which of the engine's characters to use instead, or lets you keep the name.
Example: kfm in a game without Kung Fu Man.
For a stage, it asks for both fighters. It remembers your last picks, and Debug > Restart uses them without asking again.
- The same window asks for a stage when the one after -s isn't in the engine's stages folder.
- Add... next to each pick copies the missing character or stage into the engine, so a test copy of M.U.G.E.N or Ikemen GO can have what your main game has. It copies from another engine in your run configurations or from a file you choose: a character's .def with its whole folder, a .zip or .7z for Ikemen GO, or a stage's .def with the sprite file and music it uses. It never replaces anything already in the engine, asks first when a folder is much bigger than a character, and Cancel during the copy undoes all of it. The window also opens when the engine has no characters at all, so you can add a first one.
- Before starting the engine, the program warns you about problems that would make it stop with an error: a file of the character, stage, screenpack or storyboard that the engine won't find (a screenpack's fight screen and storyboards included), a file missing from an opponent, or a project made for another engine. That last one covers an Ikemen GO character in M.U.G.E.N, a 1.0 character in WinMUGEN and a 1.1 character in 1.0, which the program tells apart by the version Elecbyte put in each program file. Run anyway still runs it, and Options > Messages turns the warning off.
- If the engine has moved, Find it... in the error lets you point the run configuration to its new place. If no engine is set up, Add an engine... opens the options to add one. Either way, the run goes on afterwards.
- If the engine is still running, Run in engine offers to close it and start again.
- When the engine stops with an error, Engine Output comes up with its log. M.U.G.E.N doesn't write its errors to a log, so on Windows the program reads the error box M.U.G.E.N shows and puts its text there and in the status bar.
Example: "Cannot find character".
- Run in engine can play a storyboard with -storyboard.
Example: a character's intro or ending.
A storyboard or screenpack copied into the engine folder brings its fonts, sounds and music along, and a screenpack also its fight screen and storyboards with the files they use.
- If the program crashes during a run, it deletes the copy left in the engine folder the next time it starts, unless another open window of the program is still using it.
- Debug > Start on Engine works with M.U.G.E.N 1.0 and 1.1 beta 1 on Windows, and with Ikemen GO on Windows and Linux. Breakpoints, Interrupt, Continue and Step frame work like with WinMUGEN. With M.U.G.E.N, the Debug panel shows the same values plus unhitable time, fall damage and the two hit fields. The debugger reads the engine's memory there, so it only starts Elecbyte's own program for those versions. A rebuilt or patched program keeps its values in other places.

### Changed

- New pixelart icon: 32x32 and only scaled up by whole multiples, so it stays sharp.
- Engine plugins now use version 2 of the plugin interface, because the engine interface has new functions. Older plugins are skipped with a message and need to be built again.
- The guide in Help > Reference Documentation covers the whole program again, with new pages on moving around the code, cleaning up a project and Ikemen GO.
- The program checks for a new version when it starts. Options > General > Automatically check updates on startup turns this off.
- Animations > Optimize now lists its changes first: the commented-out animations it would remove, and the boxes that frames in a row share, which become one default block. Click a change to see the code before and after, with the lines that change marked. Only the ticked changes are made, in one undo step.

### Fixed

- The windows of Project > New now follow the theme.
On Windows their pages were white, so a dark theme's light text couldn't be read.
- The Animations and Backgrounds editors now play at 60 ticks a second of real time. Before, they counted timer ticks, and Windows often fires timers late, so animations played slower than in M.U.G.E.N.
- The animation and frame selectors work while an animation plays, like in Fighter Factory. Picking another animation stops playback, and the frame selector keeps it playing. Before, they did nothing until playback stopped.
- Help > Reference Documentation in a browser set to dark mode: code, keys and table headers had light boxes behind light text and couldn't be read. They're dark now, like the rest of the page.
- Shift+Enter in the code editors starts a new line like Enter. Before, it put a line break inside the line that neither the line numbers nor the saved file counted as a new line.
- Palettes > Clear all unused and Remove all duplicates no longer remove palettes the code switches to: the ones RemapPal and the remappal of Explod, Helper and Projectile use, and the character's colors in group 1. If a RemapPal works out its palette group with a formula, they remove nothing and tell you why. Remove all duplicates also never moves sprites onto these palettes, since RemapPal would then change their colors too.
- Load backup now tries again for about half a second when another program has one of the files open.
Example: an antivirus scanning it.
Before, the restore could stop with an error.
- Emulator: when a state file has the same [Statedef] twice, the first one runs, like in M.U.G.E.N. Before, the last one did.
- Debug > Start on Engine: pos x in the Debug panel is now the number the Pos X trigger gives, counted from the middle of the screen. Before, with WinMUGEN it showed the position on the stage plus 160. Breakpoint conditions can use Pos X now too.
- StateTypeSet accepts value as an old name for statetype, like every version of M.U.G.E.N and Ikemen GO does. Before, the checker called it an unknown parameter.
- Emulator: an attack started by AnimElem now hits once. Before, it hit again every time the hit pause ended, so the attacker stayed frozen on one frame while the hits kept counting.
- The checker now has the right M.U.G.E.N version for 41 more parameters, controllers, triggers and sections, checked against Elecbyte's release notes, docs and stock files:
  - WinMUGEN: the Trans controller, the command file's buffer.time, and a stage's alpha, [Reflection] intensity, and [Shadow] intensity and fade.range.
  - M.U.G.E.N 1.0: RemapPal, HitDef's forcenofall, a stage's p3 and p4 start positions, the team1 and team2 keys of [Combo], the versus screen's match element, pN.name.spacing on the select and versus screens, a storyboard layer's endtime, and bgm.loopstart and bgm.loopend in a storyboard scene.
  - M.U.G.E.N 1.1: sysexplodN.angle on the select screen.
  - Ignored since 1.0: [Data] volume, and a stage's bgvolume, which 1.0 replaced with bgmvolume.
- The checker no longer warns that a WinMUGEN stage using alpha or [Reflection] intensity needs M.U.G.E.N 1.0. It takes up to 30 numbers in a select file's arcade.maxmatches and team.maxmatches, like M.U.G.E.N 1.1, where it used to stop at 10. Zoom's camerabound and stagebound are Ikemen GO parameters, which the checker used to take for M.U.G.E.N 1.1 ones.

## Version 1.1.2 (9 November 2026)

### Added

- The mouse wheel zooms the Offset viewer and the Throw creator, one step per notch, with the origin staying in place as in Fighter Factory.

### Changed

- The help pages, the state controller templates and the new character template use American spelling, like the rest of the program. MUGEN's own names keep Elecbyte's spelling, so DefenceMulSet stays as it is.

### Fixed

- When the Sounds editor opens, the first sound fills the width. Before, it often took up only a small part of it.
- Increase zoom, Decrease zoom, Actual size and Fit screen size work in the Sounds editor and in the emulator. In the Sounds editor they step like Fighter Factory's: by hundredths up to 0.1 pixel per sample, then 0.15, 0.2, 0.25, 0.5, 0.75 and whole pixels from 1 to 32.
- In the Sounds editor the wheel and the zoom buttons stop where Fighter Factory's do. Zooming in ends at 32 pixels per sample, and zooming out at a third of the fitted size (0.02 pixel per sample at the least).

## Version 1.1.1 (8 November 2026)

### Changed

- Ogg Vorbis sounds are read with libvorbis, the library that already saved them. stb_vorbis is gone.

### Fixed

- SFF files where a sprite links to a sprite that comes after it open the way they look in Fighter Factory.
- Damaged sprite and sound files open. The sprites and sounds that can be read are there, and the Issues panel lists what was wrong with the others. Files the project names that aren't on disk are listed there too.
- File names that a game file writes with backslashes or in another letter case are found on Linux.
- Run in engine works for a character in a folder with a space in its name.
- Run in engine copies only the sprite and music files of a stage, and only into the engine folder. Before, a stage could name any file, even a program library, and it was copied next to the engine.
- Names in game files that point to another computer (`\\server\share`) aren't opened, and neither are Windows shortcuts, which can point to one. Windows would sign in to that computer. The Issues panel lists them.
- Lua scripts and presets load only source code. A preset that runs too long is stopped, so it can't hang the program at start.
- A sprite or sound file whose entries point to the same data many times can't use up the memory, and neither can a tiny sprite that claims to be huge. Archives that unpack to more than 50 times their size (2 GB at least) aren't unpacked.
- Archives can't put files outside the folder they are unpacked into, also on Linux, where letter case matters.
- Text from game files shows as written in messages and tooltips, also when it looks like HTML.
- The update check only opens this project's release page.
- The About box shows the GPL terms only, without the part at the end that is a template for authors of other programs.

## Version 1.1.0 (1 November 2026)

### Added

- Tooltips like Fighter Factory's. Buttons show their long description without the shortcut, and the check boxes in the panels show their caption. The palette grids show the color under the pointer as R, G, B, A, and resting on an underlined word in the code editors shows its issue. The Issues tab tells how many errors or warnings there are. Code trees, debug variables and Advanced Search results show their own text, which helps when it's cut off.
- Mouse pointers like Fighter Factory's. The graphic workspaces show an open hand where a drag moves the view, and the hand closes while you drag. Things you can drag, like the sprite or a contact box, show the four-way arrow, and guide lines and box handles show resize arrows. The image editor hides the pointer for its drawing tools and marks the pixels under the brush instead. The sound tools have their own pointers, and in the code editors the pointer hides while you type.

### Changed

- A drag that starts on the rulers moves the view, and dragging on the timeline goes through the frames. The Offset viewer and Throw creator can be moved around with the mouse.
- Paths in tooltips use forward slashes, like Fighter Factory.

### Fixed

- The sprite is drawn with the palette chosen in the Palettes panel, in the Sprites editor and in the image editor, also with Switch to the sprite palette on. Saving the image keeps the sprite's own palette.
- Remap pen: the right and middle buttons paint the pairs the other way round, and a slot with only the color to replace makes it transparent. Its slot bar draws each cell apart, like Fighter Factory's.
- Palette edits made while the image editor is open keep the changes on the canvas. The paint bucket fills with any mouse button, and Move selection moves with any button.

## Version 1.0.0 (6 October 2026)

The first full release. It has all the editors and tools of Fighter Factory Studio 3.7 for M.U.G.E.N with their options, and the emulator with its debugger. Projects can also be debugged in WinMUGEN. There are downloads for Windows, Linux and macOS.

### Added

- Animations editor: the current frame is drawn over the timeline with its sprite, offset, flip, scale and angle, along with the player axis, the frame offset (secondary cross), the extra cross, rulers and guide lines. Dragging the sprite moves the frame offset. The panel edits the animation's number and name and the frame's sprite, offset, time, flip, transparency (with source and destination), loop start, scale, angle and interpolation, and can show an onion skin frame from any animation.
- Contact boxes: you draw them in a drawing mode that stays on until you right click. They can be selected, moved, resized by their handles, nudged with the arrow keys, deleted, switched between attack and collision and between regular and default, copied from the frame before, copied to every frame with the same sprite, and cut, copied and pasted. Default boxes show on the frames that use them, in the engine's default colors.
- Animations menu: New, Open, Add (with name, number and time), Delete, Duplicate (with a new number if you want), Add and Delete frame, Apply offset, time, flip, transparency and scale to all next frames, the Alignment Tool (offsets, box resizing and scaling for the animations you pick), Optimize, Play and Stop (60 ticks a second, looping at LoopStart, holding endless frames, with interpolation), Edit code (the whole file in the code editor, with the current animation and frame following the cursor), Edit animation code (one animation in its own window) and Save as animated GIF (scale and speed). The Sprite explorer adds frames to the current animation or makes new animations from a group's sprites.
- Every change made in the visual editor only rewrites the lines it touches, written the way Fighter Factory writes them, as one undo step in the text it shares with the code editor.
- Sprites > Switch to the frame's sprite: the Sprites editor shows the sprite of the current frame in the Animations editor.
- States > PalFX editor: shows a PalFX controller's values on the project's sprites (with the sine moving), loads templates from the palFX folder, and Insert puts it in the editor.
- Issues lists the lines in animation files that can't be read.
- Sounds editor: the current sound's waveform (one band per channel, a time ruler in ticks, the cursor and the selection) with six tools (Move view offset, Zoom, Free selection, Move selection, Horizontal and Vertical resizer). The panel has the sound selector, group, index, the sound's format and length, the volume, the current sample and the selection. Waveform changes (Remove selected, Fill silence, Fade in, Fade out, Cut, Copy, Paste and the move and resize tools) wait until Save changes, which makes them one undo step. Discard changes throws them away, and leaving the sound or the editor with changes waiting asks first. Play, Play with loop, Pause and Stop start from the cursor, and the status bar shows the cursor, the selection and whether it's playing.
- Sounds menu: New, Open, Save as, Add (numbers from the file names or counting up), Delete, Duplicate, Change sound, Save sound as (WAV, OGG or FLAC), Resample (channels, rate and bits for the sounds you pick), Delete group, Rename group, Export (FFE and SndMaker lists with the WAV files) and Import (FFE, asking what to do with numbers already used).
- Palettes panel (on the right of the Sprites editor): the palette selector, Switch to the sprite palette, group and index, and the palette grid (select with click, Ctrl+click and Shift+click, double-click to edit a color with alpha, drag a color onto another slot). Palettes menu: Add (from palette files, or an empty 32-color palette), Delete, Remove all duplicates, Clear all unused, Clear, Change (ACT, PCX, PNG, GIF, BMP, PAL, ACO, ASE and Corel Painter swatches), Save as (ACT), Switch color count (32 and 256, and the colors come back), Exchange position of selected colors, Set the color of the selected slots, the Color picker, Apply to the sprites and the Remap tool. Palette color changes are undo steps of the sprite file, and Palettes > Undo and Redo reach them too.
- Advanced palette editor (Tools menu): the current sprite from the Sprites editor with its palette, next to a free image and palette, each with its own undo history and zoom. It can open and save palettes and images, add the palette to the sprite file, make a palette from images, put the palette into image files, make optimized and grayscale palettes and gradients, set colors, remove repeated colors, add the other palette's colors, fit the image to the palette, sort by tone, swap and invert colors, and apply twelve color effects. It also has hue, saturation and RGB sliders with a live preview, the mask, the color picker, sending colors and selections between the two palettes, and Commit changes and Commit sprite changes (with the palette handling dialog).
- Run in engine can also run projects in Ikemen GO, and offers its log folder after the run.
- Backgrounds editor (stages, screenpacks and storyboards): every element of the background group picked in the Backgrounds menu is drawn at the current tick the way the engine draws it (scrolling by delta, velocity, sine waves, tiling, parallax, 1.1 scales, animations and blending), with the screen edges, the players' start positions and the timeline. A click selects the element on top, dragging moves it, and the selection shows its tile and window. Play (with Pause and Stop) runs the group at 60 ticks a second inside the screen, and the arrow keys move the camera inside the stage's bounds.
- The element panel edits the name, type, sprite or animation, masking, start, delta, velocity, ID, layer, link to the element before, tiling and spacing, transparency (with source and destination), parallax (width or x scale), Y scale, 1.1 scale start and delta, the window and its delta, and both sine waves. The Controllers panel edits the controller definitions (name, loop time, up to ten element IDs) and their controllers (name, type, values, X and Y, time). Backgrounds menu: Add, Remove, Duplicate, Play, Pause, Stop and the Controllers commands. The Organizer hides elements and changes their order. Each change only rewrites the keys it changes, as one undo step in the definitions text it shares with the Definitions editor.
- Screenpacks also open their select.def in the Definitions editor.
- Project > New: the Project template window lists the template scripts of each category (`scripts/project/<category>/<name>.lua`, with a .png or .svg icon). The Empty template that comes with the program asks for a character, stage, font or storyboard and opens a blank project of that kind in the Definitions editor. Its files only live in memory, made from the engine's blank files (data/engines/mugen/new), have no name until they're saved and don't go in the history. Project > Save asks for a name for each changed file in turn ("Save definitions as..."), and saving the definitions puts the project on disk. New projects without a name are called "Project 1", "Project 2" and so on.
- Project template scripts: wizards and pages, radio buttons, check boxes, labels, line edits, combo boxes, spin boxes and layouts, message boxes, FF.translate, FF.emptyProject and FF.projectFromFile (also as a copy, whose files stay unnamed and changed until saved), and each engine's lists of values (MUGEN.ProjectType).
- Project > Open from archive: opens the project in a ZIP file (its first definitions file), unpacked into a folder of its own that is removed when the project closes. Saving one of its files asks where, starting in the archive's folder. Nothing is written into the archive. The history remembers the archive.
- Project > Open single file: each file you pick opens as its own project ("Project 1" and so on) in the editor for its kind, saves where it is and stays out of the history.
- Project > Save as: the whole project, with your changes, is written to the folder you pick with the definitions file renamed, and you go on working from there.
- Project > Create backup writes a ZIP of the project's files, with your changes, into a "backup" folder next to it (`04.10.2026_10.32.40_pm_.zip`). Options > General > Make a backup before loading a project writes one (`..._Auto.zip`) every time a project is opened. Project > Load backup lists the backups in the Restore backup window, writes the one you pick over the project's files and then loads the project again.
- Options > General > Auto save: every few minutes, each changed file that has a name is saved where it is, quietly, and keeps its undo history.
- Options > General > Cache type: Memory keeps every sprite image it has read. Hard disk (low memory usage) keeps a few in each editor and in the emulator and reads the others again when they're needed.
- File watcher: a project file changed by another program is loaded again, asking first or not as Options > Messages > Reload watched files on modification says ("File modified"). Saves made by the program itself aren't reported.
- View > Organizer: rows can be dragged to a new place in every editor that has it (one undo step each).
- View > Organizer in the Animations, Sounds and Commands editors: their animations ("0 - Standing"), sounds ("0, 1") and commands (by name) move one, ten or all the way up or down, one undo step each. Organize automatically sorts animations by number and sounds by group and number. A double-click shows the item.
- Animations and Sounds > Import from another project: brings in the animations (with their comment line) or sounds of another open project, under new numbers picked in the list on the right, after the current one. For numbers already used it asks, replaces, skips or adds them anyway. Import sprites also brings the sprites the animations use that the project doesn't have.
- Tools > Export to HTML: a web page about a character or stage made from a layout (`data/engines/mugen/layouts/<kind>/<name>/`, with `!ff <key>!` placeholders). It has the details from the definitions, the e-mail, home page and comments you type in, the portrait, the standing animation as a GIF for each palette, and the commands you pick drawn with button and direction pictures (made for layouts that don't have their own). For stages it has a still picture and an animated GIF of the backgrounds, at the size, frame rate and length you pick. The page uses the character set the layout asks for.
- Tools > Script editor: write, open, save and run Lua scripts. The toolbar has New, Open, Save, Save as, Run and Save for translation, and the code editor highlights Lua. Run shows what debugOutput() and print() write in the output box, and the errors in the message list (double-click to go to the line) and in a "Script error!" box. On the right, the engine and the script type pick the folder whose scripts are listed (double-click to open one). The window remembers its place and size.
- Tools menu scripts: every .lua file in scripts/tool (and in an engine's scripts/tool) becomes a Tools menu item that runs the script and its main(). A "Quick action script" you can change comes with it.
- The Lua API (see the Lua scripting document): the FF functions for projects (projectCount, projectAt, currentProject, currentEngine, engineList, engineByName), FF.emptyProject and FF.projectFromFile opening their project right away, the lists of values (FF.Filter, FF.FileType, FF.Mode, MUGEN.ProjectType with the same numbers as Fighter Factory and so on), and classes for projects and their files, code documents and cursors, sprites, palettes, animations with their frames and contact boxes, sounds, archives, files and widgets.
- Save for translation writes a Qt Linguist file with the texts of a script's FF.translate calls. A script's own translation (`<name>_<language>.qm` next to it) is used when it runs.
- Breakpoints: Debug > Toggle breakpoint (on the code editor's current line), or a click on the strip left of the line numbers, marks a line. Debug > Add breakpoint... opens the Breakpoint window (file and line, function, memory address or frame, with enabled, condition, ignore count and one shot). The Debugger panel lists them with their state icon, number, function, file, line, address, condition and ignore count, and can edit, turn on, turn off and remove them.
- Emulator: the project runs inside the program in an engine that works like M.U.G.E.N, using the engine folder it's in (or the one picked in the panel). A character fights itself or another character from the engine folder on its stage, played with the keys set in Options > MUGENext. A stage or fight screen project is shown with the engine's character, a storyboard plays its scenes, and a motif shows the system screen picked in the panel (title menu, versus, continue, victory, win, survival results). The match follows the engine's rules: states and controllers, triggers and expressions, physics, hits, guarding, throws, reversals, helpers, explods, projectiles, pauses, and rounds with intros, KO, time over and win poses. Changes you haven't saved in the editors are used.
- Emulator screen: the stage's layers, the players, effects and sparks in sprite priority order with the engine's palettes (an SFF v1 character's pal1, RemapPal), palette effects (PalFX, AllPalFX, BGPalFX), after-images, transparency and screen effects. Also the fight screen from fight.def (lifebars, power bars, faces, names, timer, combo counters, win icons and the Round, Fight, KO and winner calls in its fonts), the KO slowdown, and View > Attack box and Collision box over the game. The mouse wheel zooms. Sounds play with the engine's channels and panning, and the announcer's from fight.snd.
- Emulator drawing: the camera zooms the way a stage's [Camera] zoomout, zoomin and startzoom say (each background element by its zoomdelta), and the Zoom controller moves and scales the view (pos, scale, lag, time). CameraZoom, GameWidth, GameHeight and the edge triggers follow the zoom, and the fight screen keeps its size. Shadows are drawn the way the stage's [Shadow] says (intensity, color, yscale, fade.range, xshear) under the players and helpers (with their shadowoffset, Offset and AngleDraw), under explods with a shadow and under projectiles with projshadow. AssertSpecial noshadow and globalnoshadow hide them. Reflections show when [Reflection] has reflect = 1 or an intensity. Explods turn around their x and y axes (xangle, yangle), seen in the engine's fixed perspective. Helpers, explods and projectiles with ownpal keep their palette when the owner uses RemapPal later, and take the one from remappal. Projectiles leave after-images (afterimage.time, length, timegap, framegap, trans and the palette effects).
- Emulator panel: Versus or Training, Self or Random enemy, rounds, round time, explod mode (M.U.G.E.N 1.0 or 1.1 rules, or by each character's version), debug info under the players, and the training options (dummy control Cooperative, AI with its level, or Manual; stance; auto guard; distance; button jam), which work while the match is running. Training fills life and power back up and nobody gets knocked out.
- Emulator debugging: every match is a debug session. It stops at breakpoints on [State] and trigger lines (with conditions, ignore counts and one shot), at frame and data breakpoints, and on Debug > Interrupt. Step into, over, out and frame go on from there. The line it stopped on opens with the current line marker. The Debug panel shows the values of the match and of each player (life, power, position, velocity, states, var, fvar and more), which can be watched in the Watch lists or get data breakpoints. The Debugger panel shows the call stack.
- Emulator: more of what characters other than Kung Fu Man use. HitDef's affectteam, chainID and nochainID, hitonce, p1getp2facing, forcestand, forcenofall, snap, mindist and maxdist, juggle points (StateDef juggle, air.juggle, nojugglecheck) and mugen.cfg's power multipliers. Also StateDef facep2, the ReversalDef spark and sound, Width's edge, DestroySelf's recursive and removeexplods, Pause's endcmdbuftime, RemapPal of every palette, MakeDust's spacing, GameMakeAnim's random, PlaySnd's volumescale, Explod's angle, helper names and ownpal, and AssertSpecial noBG, noFG, nobardisplay and nokoslow. New triggers: Name, P1Name to P4Name, AuthorName, StageVar, PlayerIDExist, IsHomeTeam, TeamMode and HitVel, and M.U.G.E.N 1.1's screen and camera triggers (the edges, CameraPos, CameraZoom, ScreenWidth, ScreenHeight, GameWidth, GameHeight). HitDefAttr still reads an attack after it hit, ScreenPos Y counts from the top of the screen, Const gives sizes as whole numbers, and wrong variable numbers, animation elements and redirection IDs give bottom.
- Debug > Start on Engine (Windows): the project runs in WinMUGEN the same way Run in engine runs it, with the run configurations from Options > MUGENext, and the debugger watches the engine while it runs. The Debug panel shows the game's values and each player's and helper's (life, power, position, velocity, states, ctrl, palette, multipliers, var, fvar, sysvar, sysfvar and more). data/engines/mugen/debug.xml says where to find them, and the ones it leaves empty show N/A. Interrupt and Continue pause and resume the engine, Step frame runs one frame, and a breakpoint inside a state stops when one of the project's players or helpers goes into that state, with the current line on its [Statedef]. Frame and data breakpoints, conditions, ignore counts and one shot work like in the emulator. Step over, into and out need the emulator. Stop closes the engine and removes its copy, and Restart starts it again.
- Emulator hits: a hit or guard against an opponent in the corner pushes the attacker back by the HitDef's ground.cornerpush.veloff (or its air, down, guard and airguard versions, with the engine's defaults). A lying opponent knocked up by down.velocity only bounces when it lands if down.bounce is set. ForceFeedback is read and does nothing, since there's no rumble.
- Emulator music: the stage's [Music] bgmusic plays during the match (with bgmvolume or bgvolume, bgmloopstart and bgmloopend, and the music volume from mugen.cfg) and pauses while a player asserts nomusic. A motif's title, versus and victory screens play their [Music] bgm, and a storyboard's scenes play their bgm with its loop, volume and loop points. WAV, OGG and MP3 files play from the engine folder, and MIDI stays silent.
- Emulator stages made for another size ([StageInfo] localcoord, like 1280,720) are scaled to the game's size. A stage wider than the screen is drawn from the bottom of the screen, raised by its overdrawlow, and a taller one is cut the way cuthigh and cutlow say. [StageInfo] xscale and yscale scale the backgrounds.
- Emulator characters made for another size ([Info] localcoord, like 1280,720) keep their own units, the same as in M.U.G.E.N. Positions, distances, velocities and sizes are converted to the game's units when they meet other characters'. A redirected trigger answers in the units of the character that asked, and a character thrown into another one's states uses that one's units. Its sprites, contact boxes, lifebar face and portraits are scaled to the game.
- Opening a project shows the "Loading project..." window over the main window, counting up in percent until the project shows, like Fighter Factory. No panel pops up as a window of its own while it loads. Dialogs have the help button (?) and their own titles like in Fighter Factory, and the windows keep the light title bar whatever color mode the system uses.
- Toolbars stay where they were dragged to (top, bottom, left or right, first or second row) the next time the program starts.
- Background tasks: loading and saving big sprite and sound files no longer freezes the window, and the progress shows in the status bar (click it to list the running tasks). Closing the program or running in the engine waits for them. Auto save can save in the background.
- Run in engine plays a character, stage or motif that's already in the engine folder right where it is, without a temporary copy (after saving it).
- Quick search in the graphic editors: find a sprite or sound by "group,number", or an animation by number or name.
- Help > Reference Documentation opens the program's own guide (editors, emulator, tools, shortcuts) in the browser.
- Downloads: a Windows installer that doesn't need admin rights and a portable ZIP, a Linux AppImage and a macOS disk image.
- Sprites > Change image asks whether to crop the new image's see-through border, which palette it gets (the Palette window), and for a linked sprite whether every copy gets it. Save image changes asks the last question too. Options > Messages remembers the answers.
- Options > Messages > Can't save empty sprite list, Can't save 8-bit sprites without palette and Can't save empty sound list stop those saves. When they're unticked, sprites without a palette can get a gray palette before saving.
- Options > Graphics: Invert sprite axis (the Sprites editor's axis boxes show the image's offset from the axis), Contact box over axis and Colors fit available space (the Advanced palette editor's grids fill the window's width).
- Project > Open from archive opens RAR files (RAR 4 and 5) as well as ZIP files, through the RAR extension, and the Archive class in scripts reads them too. Extension plugins can add other formats.
- Options > Graphics > Renderer: with Automatic or OpenGL, the Sprites, Animations and Backgrounds workspaces, the image editor and the emulator are drawn with OpenGL (DirectX also uses OpenGL, since Qt 6 has no ANGLE). Native painter draws them in software. If the OpenGL driver crashed before the first frame, the next start uses the native painter. The status bar shows which renderer is used.
- Classic and Ultimate icon sets with their own pictures (from the Tango theme) for the icons those presets change, like Fighter Factory: file actions, clipboard, the sprite, animation and sound editors, contact boxes and palette tools. The other icons are the Nuvola ones.
- Windows: each project tab gets its own preview in the taskbar, showing the character's big portrait. Clicking it shows the tab, and closing it closes the project.
- The program can be translated. Qt's lupdate collects every menu, action, panel and message text (see the Contributing document).

### Fixed

- Saving a big sprite or sound file on a busy computer no longer makes the program ask whether to load it again. The file watcher now waits until a save running in the background is done.
- Run in engine also copies the other files a character's definition names, like the palette files of WinMUGEN characters, which wouldn't load without them.
- Keyboard, the same as in Fighter Factory: clicking a selector bar (sprites, animations, frames, sounds, backgrounds, palettes, onion skin) gives it the keys. Right or Up and Left or Down go through the items, PgUp and PgDn jump by 10, and Home and End go to the ends. The Sounds tool buttons hand the keys to the waveform, where Left and Right move the cursor (and pause), Shift+Left and Shift+Right move the end of the selection, and holding Ctrl uses the Move view offset tool. Picking a code editor, the Backgrounds editor or the Emulator gives it the keys, and so do the image editor's tools (the canvas), Backgrounds Play and the start of a match. Enter on a code tree entry goes to it, like a click.
- The side panels fit their width like in Fighter Factory. Their controls share the panel's columns evenly and get smaller when there isn't enough room (long text is cut), and spin boxes keep room for the value next to the arrows. Before, the controls ran past the right edge and the panel scrolled sideways.
- Every theme is easy to read. The recent projects on the Welcome page (dark blue on the dark themes before) use the theme's text color on raised buttons like in Fighter Factory. Open code editors take the colors of a theme picked later. The rulers of the graphic workspaces and the Offset viewer, the animation timeline and the waveform follow the interface style (light on the light styles, dark on the dark ones), and the waveform uses the color set's sound wave color.
- The Sprites and Animations workspaces and the image editor are drawn over the color set's workspace gradient (Background start and end) the way the color sets say (they used a fixed dark gray before). The Script editor's background and text follow the color set like its highlighting does.
- Setting the Sounds editor's Current sample moves the cursor and pauses, like in Fighter Factory.
- The first run window draws each theme's picture in that theme's own colors (Ultimate's was shown dark).
- The snippet editor uses the code font from Options > Code, Options > Interface's scale works over its whole range (0.2 to 10), and the line between a stereo sound's channels shows on every theme.
- The PalFX editor's preview colors a sprite the same way the engine and the emulator do ((color + add) x mul / 256 after the weighted gray of Color), so the preview shows what the match will.
- Zooming with a touchpad or a smooth scrolling wheel works in the graphic workspaces, the image editor, the waveform and the emulator (small scroll steps add up).
- The emulator's status bar names the renderer that's used, and the yellow note in Options > MUGENext has the right style.
- Speed: the emulator reads the players' keys and its drawing options once (it read them on every tick before), and the status bar no longer searches the window every time the mouse moves.
- Throw creator: numbers typed one after another in Group or Index undo together, the way typing text does in Fighter Factory (the first key, then the rest).
- Same as Fighter Factory: a pasted image editor layer is named after the layers under it ("Layer 1" over one layer), Decompress on load stays on for SFF v1 files, Sounds > Save only works in the Sounds editor, and undo and redo in the image editor leave the selection as it is.
- Sprites editor, the same as in Fighter Factory: Group and Index change the sprite right away when you click an arrow or press a key, or press Enter after typing (they waited until you left the box before). View turns off Secondary cross and Extra cross, which only the Animations editor draws. Centralize origin puts the axis in the middle of the whole workspace, rulers included.
- The code editors now work like Fighter Factory's: the first Down in a completion list picks the current word, Shift+Tab types a tab (over a selection too), and Auto-format respaces the trigger lines of every controller, Null too.
- A double-click on a run configuration in Options > MUGENext doesn't open anything, the same as in Fighter Factory (Edit opens it).
- The Definitions trees of stages, screenpacks, storyboards and fonts look like Fighter Factory's: each background family under one entry ("BG", "Title Backgrounds", a storyboard's "BG0"), animations as "Animation 180" (in a storyboard "10 - \<its comment>"), and a font's "FNT V2" and its type.
- The Emulator's Start button, the Palettes switch in the organizer and the four buttons of the Sprite explorer show icons like in Fighter Factory (the Sprites or Animations editor's ones, with their names as tooltips). Their text used to be cut off. Start is off while the match runs (Stop is in the Debug panel).
- The palettes of SFF v1 and v2.0 files have their first color see-through and the others solid, like in Fighter Factory. The fourth color byte in M.U.G.E.N 1.0's files isn't alpha (Kung Fu Man's palettes looked empty in the Palettes panel and the Advanced palette editor, and its Save image wrote them see-through). Files that weren't changed still save byte for byte.
- Subtractive blending (trans = sub, an animation frame's S) in the emulator and the Backgrounds editor works like in the engine. It takes the image away from what's already there and stops at black. Before, it drew the difference, so the title screen's dark menu strip showed light green. Weighted adding now clips the sum (it clipped the weighted image before).
- Options > Interface > Font size sets the size of labels, buttons, fields, tabs and headers. It starts at 12 points, to match Fighter Factory's bigger interface text. Lists, trees and tables keep the system size, like in Fighter Factory.
- The code editors use the font from Options > Code (Courier New 10 by default) like Fighter Factory does. Before, they showed the text in the interface font.
- The code toolbar's issue list shows each message on its own, and messages name versions in full ("Parameter deprecated in M.U.G.E.N 1.0"), like in Fighter Factory.
- Options > Interface > DPI Scaling scales the whole interface (panels, toolbars, icons and text) from the next start, like Fighter Factory, which also warns on Apply that the change needs a restart.
- A definitions file without mugenversion is a M.U.G.E.N 1.0 project when it has a localcoord or a [FightFx] section, the same way Fighter Factory decides (M.U.G.E.N 1.0's fight.def showed "DOS M.U.G.E.N beta").
- The Animations editor works like Fighter Factory's: the 1 px buttons are called "Move 1px up", "Move 1px to the left" and so on, Ctrl+click on a contact box leaves the selection as it is, and the check boxes show their status tips (Start loop in this frame, the interpolation boxes, "Enable OnionSkin").
- The Backgrounds editor works like Fighter Factory's. View > Main cross, Secondary cross, Rulers, Guide lines, Zoom and Centralize origin work on it. The elements are drawn over the magenta clear color without the workspace's background picture. The selection and its window get an outline from the first click on the canvas, and Masked and Link to previous show their status tips. Run in engine of a screenpack also copies its own fight screen definition.
- Scripts: ParentProject saveAs(fileName), backup() and restoreBackup(fileName) work (Project > Save as, Create backup and Load backup). They gave errors before.
- The small "Loading project..." and "Saving..." windows show while a project loads and while Project > Save writes, like in Fighter Factory (they don't take the keyboard away from the main window).
- Save image (aligned) and the Sounds editor's Export show progress windows like Fighter Factory's, "Saving images..." and "Exporting sounds...", which can be canceled.
- Image editor: with the Remap pen, left and right clicks on a palette color set the current slot's source and replacement, like in Fighter Factory (they set the foreground and background before).
- The snippet list works like in Fighter Factory. Picking with the keyboard (Enter in the list, arrows in the box) puts the snippet in and the editor gets the keys, picking with the mouse only selects, every code editor shows the same pick, and the list shows 10 rows.
- The Action list comes back on the side where it was and as wide as it was (action_list_area, action_list_width), like in Fighter Factory.
- Run configurations without an icon show the Run in engine icon in Options and in the Run in engine list (Fighter Factory shows a default engine icon there).
- The code view's right click menu lists the standard items without shortcut texts, like Fighter Factory's (the Code submenu keeps its shortcuts).
- The Range dialog (Crop image, Save image aligned) shows the icon of the command that opened it, and the Add sprites dialog shows the star from Add, like in Fighter Factory.
- When you use an editor's command from another editor (its menu, a toolbar, or a control placed in another panel), its editor shows first, like in Fighter Factory.
- Save as in every editor is titled by the kind of file ("Save animations as..."), and outside the project folder it asks "External file!" and writes a copy, like Fighter Factory.
- Sprites > Add with "Ask to share identical sprites" shares them without asking, like Fighter Factory does. Open all and Remove all breakpoints stay on with empty lists.
- Options that did nothing now work: the onion skin effect (Monochrome, Lighter, Darker), the contact box opacity, the crosshair style (Modern, or Custom pictures), the DPI scale factor of the interface style and the undo limit of sprite and sound files.
- The Welcome page without recent projects offers "Open project...", and Remove selected ends edit mode, the same as in Fighter Factory.
- An empty sprite or sound list turns off the commands that need one (Delete, Export, Change image, Play and so on), like in Fighter Factory.
- The status bar's Position is rounded down to the unit under the mouse, like Fighter Factory's.
- The close button on file tabs works. A changed file asks Save, Discard or Cancel, and closing the last file of an editor closes that editor for the project. With "Enable closing last open file" off, a single file shows no tab bar.
- Same as Fighter Factory, the project tab doesn't show a changed mark (the file tabs do), and editors whose files don't exist aren't offered (Definitions, Sprites and the Emulator always are).
- Changing the preset (Options > Interface) with a project open keeps the editors' panels working. They showed empty values until the project was opened again.
- Kung Fu Man from M.U.G.E.N 1.0 opens without errors in Issues. Sounds and animations from the fight data (F5, F72), PosFreeze x/y, ReversalDef sprite priorities, an empty first part of hit attributes, and empty attributes that cancel a ReversalDef or HitOverride are all accepted.
- Closing the last open project and then opening another no longer crashes the program.
- A motif's select and fight files are checked, highlighted and completed as select and fight files. Before, they were treated as part of the system file, and Issues listed their blocks as unknown.
- On Windows, saving no longer fails when another program (an antivirus or an indexer) is reading the file at that moment. The file is written again a few times before an error is shown.
- Also like Fighter Factory: the lines changed since a file was loaded get a red bar next to the line numbers in the code editors and in the Script editor, whose right click menu ends with the Code submenu. Project > Save asks for commands and states with Fighter Factory's filters (`Commands (*.cmd *.*)`, `States (*.cns *.st *.*)`, `All files (*.*)`). A click on the current bottom panel tab opens the collapsed panels (it only collapsed them before). Options > Apply keeps what the editors' panels show (the onion skin, transparency and so on) unless the preset or the language changed.
- Options work right away in the open editors: the onion skin's effect and opacity in the Sprites editor and the graphic options in the Backgrounds editor (Sprite over guide lines, crosshair, background). "Use system native open dialog" works for every open dialog (before, only Project > Open used it).

### Fighter Factory bugs fixed here

- A DPI scale makes the style's sizes bigger once, along with the rest of the interface. Fighter Factory scaled them a second time, so tabs and the status bar grew about twice as much as everything else.
- The completion list opens under the text cursor. Fighter Factory opened it about 80 pixels (the width of the line numbers) to the left.
- A snippet's decimal fields put in the number you typed. Fighter Factory put in nothing.
- Guide lines stop on whole pixels when you drag them. Fighter Factory could leave a guide between pixels, where it doesn't line up with the sprite anymore.
- Backgrounds editor: Fit screen size fits the screen frame. Fighter Factory fits every element of the group, so one placed far away moved the view thousands of pixels off.
- Emulator: palette and screen effects last their full time in frames (a PalFX with time = 1 shows for one frame).
- Saving sprites without a palette says how many there are (Fighter Factory showed "%n").
- A sound file with a sound that has no samples can be saved (Fighter Factory crashed).
- Animation numbers used twice are reported in Issues, and Duplicate only takes a number as the new number.
- An animation keeps one LoopStart, deleting a contact box numbers the rest from 0 again, Switch Contact box type keeps the box selected, and Optimize only turns repeated boxes into default boxes where the later frames keep the boxes they had, without leaving runs of empty lines.
- The Alignment tool's Scale Contact boxes never makes a box narrower than one unit. GIF delays add up exactly, the GIF shows the 1.1 scale and angle and keeps transparency for true color sprites, and the save dialog starts in the project folder.
- The cursor position is rounded down, the onion skin label follows Find animation, typing in text mode keeps the frame under the cursor, and the animation code window opens on the screen and asks before throwing away changes that weren't applied.
- The onion skin's frame bar covers the onion animation's frames from the start (Fighter Factory allowed 0 to 99 until the onion skin was first used), and the status tip of Delete all Contact boxes of current animation is spelled right (Fighter Factory has "Contact boxs").
- Sounds: positive samples are drawn above the middle line, Fade in and Fade out work, and Stop and the end of a sound put the cursor back at the start. Numbers used twice are reported in Issues.
- Sounds: the Zoom tool zooms in twice as close around the mouse and a right click zooms out twice as far (Fighter Factory jumped to an extreme zoom). Ogg Vorbis files are saved whole (Fighter Factory cut them short). A selection dragged to the left is stored from its left end, the information label and the total time follow waveform changes, and the import question reads "Do you want to replace it?".
- Sprites: the Scale contact boxes question reads "use these" (Fighter Factory has "uses theses"), the Group question names the file (Fighter Factory showed "%1"), and the number question is titled "Conflict" (Fighter Factory has "Confict"). Fit screen size centers the sprite (Fighter Factory put it in different places, sometimes below the bottom edge). The Sprite explorer's previews follow changes to the sprite list (Fighter Factory kept the old ones after an import).
- The Add dialogs for palettes and sounds count "1,2,3,4,..." (Fighter Factory has "1,2,3,5,..."). The Advanced palette editor asks "Generate optimized palette?" and has the caption "Send selected colors to the right palette" (Fighter Factory misspelled both), and its Add different colors from the other palette fills the empty slots (in Fighter Factory it did nothing).
- Palettes: Delete and Remove all duplicates move the sprites to the palette that's left (Fighter Factory left them without one), and Delete asks when the palette is used. Clear all unused no longer skips the palette after each one it removes, and Clear asks first. Dragging a color onto another slot can be undone, the outline of the selected slot shows on every color, and the Save as dialog is titled "Save palette". Clearing the Remap tool draws the sprite again right away and its columns fit. 8-bit sprites without a palette and palette numbers used twice are reported in Issues.
- Backgrounds: transparency changes keep the "trans" key, and parallax modes write "width" or "xscale" (Fighter Factory wrote "default" and "paralwidth" and reset the values). Changing the type keeps the sprite, position, tiling and blending. Renaming a controller definition or controller keeps its kind of section (Fighter Factory turned them into elements). Unused controller IDs are left out (Fighter Factory turned them into 0), and an unticked X or Y removes its key (Fighter Factory wrote "nan"). An end time equal to the start is written, Add definition works for a group without definitions, and changing a window into a mask window takes away half the screen width. Element names have no space at the end, and the players' start crosses are only drawn for stages. Visible controllers work from their time on, velocities move one unit per tick and the sine offset is a phase, like in the engine. Closing a project after editing backgrounds no longer crashes. The Null type is written as "type = Null" (Fighter Factory wrote an empty value and showed Normal), and a parallax's animation number stays in its box once set (Fighter Factory showed -1 again).
- Storyboards open without a Sounds editor, the way Fighter Factory shows them.
- Advanced palette editor: Sort colors by tones and Remove the duplicate colors keep the image looking the same (the repeated colors get colors of their own, where Fighter Factory gave them one shared color). Invert all colors inverts the colors (Fighter Factory turned their order around). The optimized palette keeps the image drawn, and Insert the current palette in the images asks before writing over the files. Add to sprites editor no longer lists the new palette twice. Switching the palette or the sprite, or closing the window, asks before throwing away changes that weren't committed.
- Project > New: the blank character's sizes and speeds fit its 320x240 size (Fighter Factory's were four times too big). Save suggests each new file under the name the definitions give it, in the folder the definitions were saved to, and a file saved under another name gets that name in the definitions (Fighter Factory suggested no name and left the definitions as they were, so a saved project couldn't find its files). A double-click on a template runs it, and the window title shows the project's name for projects without one.
- Archives: folders written with backslashes (Windows PowerShell's Compress-Archive) open, an archive without a project says so, and archives are told apart by their own path (Fighter Factory refused a second archive with a file of the same name).
- Project > Save as writes every file of the project (Fighter Factory only wrote the definitions file, which then pointed at files that weren't there, and could crash later). Single files and archive projects can be saved too (Fighter Factory crashed).
- Open single file reports the files no editor can open (Fighter Factory did nothing) and keeps a file's byte order mark when saving.
- Backups: the definitions file is stored whole and every file under its own name and folder (Fighter Factory stored a broken definitions file and gave changed files full paths as names). Load backup lists the ZIP backups it makes and restores the one you pick (Fighter Factory only listed folders and restored nothing, and threw away unsaved changes). The list is in date order and shows am or pm. A project opened from an archive backs up all its files, and a new project that was never saved can't be backed up (Fighter Factory wrote to the root of the drive).
- The file watcher asks before loading a file with unsaved changes again, even when it's set to always reload (Fighter Factory threw the changes away without a word). A sprite file that's loaded again shows its new values in the Sprites panel right away (Fighter Factory kept showing the old axis until you picked another sprite).
- Organizer: moving an animation keeps the empty lines between the actions where they were (Fighter Factory left actions without the empty line between them). Moving commands to the top or ten places down works (Fighter Factory crashed), a double-click on a command shows it in the code, and the sound file doesn't get a signature written into it.
- History: it's written as soon as it changes (Fighter Factory only wrote it on exit, so it was lost when the program didn't close normally). A recent project that doesn't exist anymore offers to leave the history, from Open recent and from the Welcome page.
- Import from another project: No in the question skips the item (Fighter Factory added a copy), and the summary counts the replaced items (Fighter Factory said none were imported).
- Export to HTML: the portrait tag has its size and is closed properly, "Author" is spelled right, every image tag is closed, the comments you type in are escaped, and the page is suggested under the project's name.
- The engine is called MUGENext everywhere (Options, the run configuration, file filters, the project template list), the way Fighter Factory shows it.
- Script editor: New, Open, closing and Esc ask before throwing away unsaved changes (Fighter Factory threw them away without a word). The title shows the file and whether it changed, and every toolbar button has a tooltip. Save for translation works and its message is worded right (Fighter Factory always refused it). print() output is shown (Fighter Factory showed it nowhere), and errors inside main() are reported (Fighter Factory hid them). A script that never ends can be stopped with Run or Esc while the window keeps working (Fighter Factory froze for good). Its Code submenu comments lines out with Lua's "--" and leaves Lua alone where it would format M.U.G.E.N code, and the script list shows a script saved into its folder.
- Scripts: wrong calls give Lua errors where Fighter Factory crashed (widgets without a parent, methods called with "." instead of ":", Sprites:find, Archive:openFile and entries with plain tables, Palette.colorTable and the code node fields). Colors, positions, rectangles, property values and sounds come back as values you can read (Fighter Factory gave back objects you couldn't use). Folder archives take paths relative to the folder and have a name and path, and Archive's absoluteFilePath, absoluteFileName and isReadOnly are functions, like the documentation says.
- Breakpoints: turning one on or off doesn't mark the file as changed (Fighter Factory asked to save the file on exit). The Breakpoint window's OK button waits for the fields the type needs (Fighter Factory took an empty breakpoint and then dropped it), Browse... is only for file breakpoints, and its file filter is written right.

## Version 0.5.0 (23 August 2026)

The Sprites editor is done (milestone M5): the sprite workspace and panel, every command in the Sprites menu, the image editor and the Sprite explorer.

### Added

- Sprites editor (align mode): the graphic workspace (zoom levels, rulers, axis cross, guide lines, backgrounds, and dragging the sprite to move its axis) and the left panel (sprite selector, name, group, index, axis, 1 px moves, decompress on load, transparency color, onion skin). Every change can be undone, and axis changes in a row merge into one. Sprites menu: Add (the Add sprites dialog with numbers from the file names, axis points, palette modes, cropping and sharing), Delete, Duplicate, Change image, Save image, Save image (aligned) with axis.txt, Resize (six filters, and it can scale the frames' collision boxes too), Crop image, Delete group, Rename group, Alignment tool, Split channels, Export (FFE and SprMaker2 lists with PNG and ACT files), Import (FFE), and Save as in the M.U.G.E.N Beta, 1.0 or 1.1 format, turning true color sprites into 8-bit. The organizer moves and sorts sprites and palettes, numbers used twice are reported in Issues, and the status bar shows the cursor position, guide lines and SFF version.
- Sprite files keep linked sprites and palettes through any change, and are written back byte for byte when nothing changed.
- Image editor (Sprites > Image editor): the current sprite on a canvas you can zoom up to 32 times. It has layers (show and hide, rename, blend modes and opacity on RGBA canvases, Add, Delete, Duplicate, Merge visible, Merge all, Play), ten tools with their options bar (Move canvas, Move selection, Rectangle and Free selection, Magic wand, Color picker, Pen, Eraser, Remap pen with 32 color slots, Paint bucket), foreground and background colors, the Select, Image (Original, Properties) and Rotation (Rotate with four filters, flips) menus, its own undo history, and Copy and Paste. Save image changes writes the visible layers into the sprite and moves its axis with the canvas. Save visible as sprites writes each layer named "group,index" into that sprite. Leaving a sprite, the image editor or the Sprites editor with unsaved changes asks first.
- Sprite explorer (image editor mode): shows the previews of a group, which can be added as layers at the canvas origin or lined up on the sprite's axis, or saved as image files.
- Sprites > Import from another project: brings in sprites from another open project with new numbers, with palette handling and a choice of what to do with numbers already used. One undo step.
- Sprites > New and Open: an empty sprite file of the project's SFF version, or another SFF, in a new file tab.
- Edit > Cut, Copy and Paste of sprites: the sprite with its numbers, axis and palette, also as a picture for other programs. Pictures from other programs are pasted as new sprites.

### Fighter Factory bugs fixed here

- Split channels gives each channel sprite its own channel, Add's Force and Exchange palette modes and "Crop before axis" work, Decompress on load is saved, Crop image treats index 0 as see-through for every range, and the status bar shows both guide positions.
- Image editor: point tools work on the pixel under the mouse (Fighter Factory used the nearest grid line). Rectangles dragged up and to the left select exactly what's between the grid lines, Move selection only fills the pixels it leaves, and the Magic wand works on palette index 1. Undoing Delete layer or a merge puts the layers back where they were, the blend mode follows undo, layers added from the explorer leave the current layer selected, turns by right angles are exact, and changing to 8-bit keeps see-through pixels see-through.
- Save visible as sprites makes the sprites that don't exist yet and keeps the editor's layers (Fighter Factory dropped both). Layers lined up from the explorer stay lined up after the canvas changed, and the explorer closes with the image editor.
- Import from another project only counts the new sprites.

## Version 0.4.0 (15 August 2026)

The Definitions, Commands and States editors are done (milestone M4), with Run in engine, the variable usage list and log, the Throw creator and the Offset viewer.

### Added

- Audio library (ofsaudio, without Qt): sample buffers with WAV conversion, reading WAV (PCM, float, A-law, mu-law, IMA and Microsoft ADPCM, MPEG), Ogg Vorbis, FLAC and MP3 (recognized by their content), writing WAV, Ogg Vorbis and FLAC, resampling, the waveform editing of the Sounds editor, and waveform peak summaries. Sound playback with a cursor, pause and loops, using miniaudio (AudioEngine, SoundPlayer).
- Project > Run in engine: the project is copied into the engine folder of the run configuration you pick (characters to chars/ofs_N, stages to stages/ofs_N.def, screenpacks to data/ofs_N) with your unsaved changes. The engine is started there, its mugen.log shows in Engine Output when it closes, and the copy is removed. Files that were already in the engine folder are never written over or deleted. Run configurations are saved in mugen_config.xml, the same way Fighter Factory saves them.
- States > View variable usage list: the code block tree shows, for each of the 60 integer and 40 float variables, the StateDefs that set it (click one to show it at the top of the editor). It follows your changes and remembers which entries you opened. Float variables and fvar(n) := assignments are listed as floats, and system variables are left out (Fighter Factory mixed them up).
- States > Insert variable usage log: the same list as a comment block at the cursor, by StateDef number, name or both, with every slot or one StateDef per line if you want.
- States > Throw creator: makes the states of a throw (attempt, throw with one TargetBind per element, held and thrown opponent) from the project's animations, shows both players on each element of the throw (the opponent drawn with the sprites of any open project, showing the thrown animation's frame at that moment), and puts the code in at the cursor. Add animation, Insert frame, Remove current frame and the Group, Index and flip fields edit the thrown animation in the AIR file directly. The text comes from data/engines/mugen/scripts/throw.lua, which you can edit. Different from Fighter Factory, the attempt uses the Start animation and the throw uses the Throwing animation, Insert frame splits at the element shown, Add animation uses its Time and refuses numbers already used, and the preview stays visible at big screen sizes.
- States > Offset viewer: a frame from one of the project's animations next to a frame from an animation of any open project, moved by an X and Y offset and flipped if you want, to work out bind and helper offsets. The viewer doesn't change anything in the project.
- New, Open and Save as in the Definitions, Commands and States editors (and the general Editor actions). New starts a file without a name in a new file tab that asks for a name when you save it, Open adds a file as a file tab starting in the editor's last folder, and Save as saves the current file under a new name.
- Engine plugins can run Lua scripts that return text (Script::callFunction) and open their own tool dialogs from their actions (Engine::toolActions, Engine::runTool).

### Fixed

- Save as: the file tab, its checks, its code tree and the project's file list now follow the file to its new name (they lost track of it before).

## Version 0.3.0 (1 August 2026)

The first preview: the main window, the file formats library and the code editors (milestones M0 to M3).

### Added

- Project setup: CMake build with presets for Windows (llvm-mingw, MSVC), Linux and macOS.
- The core library (ofscore), the file formats library (ofsformats), the shared Lua library (ofslua) and the M.U.G.E.N engine plugin.
- Engine plugins are found and loaded, with a version check.
- Unit and GUI tests (Catch2, QtTest) and automatic builds.
- Settings files (config.xml, shortcuts.xml, history.xml) with defaults and user changes.
- All the actions of the program and the M.U.G.E.N editors, with shortcuts for each editor and menu items that show their keys.
- Lua presets for the interface (Classic, Clean, Neo, Ultimate) that build the toolbars and editor panels.
- Main window: menus, Main and Extra toolbars, project tabs, the welcome page with recent projects, left and right panels, file tabs, bottom panels and the status bar. M.U.G.E.N projects of every type open.
- Options dialog (General, Interface with the keyboard shortcut editor, Messages, Colors, Graphics, Code and the M.U.G.E.N tab), About dialog, Calculator and Clipboard container. Settings can be exported to one file, settings from an older install can be imported, and default settings come with the program.
- Themes: the Dark (default), Light, Classic and Ultimate interface styles, the six color sets, and the Nuvola, Flat-Dark, Flat-Light, Classic and Ultimate icon sets with their M.U.G.E.N extras, made from openly licensed icons by tools/iconsets/build_iconsets.py.
- File formats library (ofsformats, without Qt):
  - SFF sprite files v1, v2.0 and v2.01: reading, writing, saving files that weren't changed byte for byte, changing between v1 and v2, linked sprites and palettes, and choosing the compression for each sprite.
  - Sprite codecs RLE8, RLE5, LZ5, PCX and PNG (with exact palette indices).
  - SND sound files, WAV files (PCM 8, 16, 24 and 32-bit and float, unknown chunks kept) and FNT v1 bitmap fonts.
  - Palette files: ACT (M.U.G.E.N's backwards order and the normal one), RIFF PAL, JASC-PAL, ACO (reading) and palettes from PCX and PNG images.
  - Image tools: crop to the content, flips, nearest and bilinear resize, Scale2x, and fitting RGBA images to a palette.
- Images, palettes and tool input files for the editors (ofsformats): reading and writing GIF (all frames, local palettes, transparency, disposal, delays, looping), reading and writing BMP (1, 4 and 8-bit with RLE, 16, 24 and 32-bit), ASE palettes, writing ACO, palettes from GIF and BMP images, the six filters of the Resize dialog (nearest neighbor, bilinear, EPX/Scale3x and hqx through the hqx library), and reading, writing and exporting SprMaker2 .def files and SndMaker lists from SFF and SND files, checked against Elecbyte's sprmake2 and sndmaker.
- ofs-sffdump, a command line tool to look inside SFF files, extract and convert them, and list SND files.
- The byte layouts and odd cases of every format, in the File formats document.
- Tests on real M.U.G.E.N files on your computer and checks against Elecbyte's sff2png and sprmake2 (optional, turned on with OFS_CORPUS_KFM and OFS_CORPUS_MUGEN).
- M.U.G.E.N language data for the code editors: the syntax database (every file type, state controller and trigger from the DOS versions to 1.1), completion lists, snippets, state controller templates, PalFX presets and reference pages for controllers and triggers, with a checker and tests on real files.
- Code editors: line numbers, folding sections, highlighting of the current line, block and brackets, syntax highlighting from the syntax database, comment on and off, zoom, completion lists, snippets with input fields, and reference pages for controllers and triggers on Ctrl+click.
- Definitions, commands and states are checked as you type. Problems are underlined, listed in the code toolbar and the Issues panel, counted in the status bar, and the previous and next error and deprecation commands jump to them. ofs-validate runs the same checks from the command line.
- Text encodings: the file's encoding is detected, Edit > Encoding (also in the status bar), the default charset option, and changing tabs to spaces and back on open and save.
- Search: the quick search bar (case, regular expressions with %1 captures, backwards and wrap around), the Find and Replace dialog for several lines, and Go to line.
- Advanced Search in all projects, the current project, the current file, the open files or a folder, with file and exclude patterns, results grouped by file, Search & Replace with check boxes, and the Lazy syntax fix (keywords written with their first letters are spelled out).
- Edit > Code > Auto-indent selection and Auto-format selection (lined up = signs and comments, respaced expressions), and the code editor's right click menu with the Code submenu.
- Code snippet editor (fields, preview, save, save for translation) and the code block trees of the Definitions, Commands and States editors, with Current line navigation.
- States editor: the list of state controller templates with New, Edit and Delete.
- Project explorer: a double-click opens a file in its editor.
