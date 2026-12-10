# Changelog

## 1.5.11 - 2026-12-10

- Frame skip (Settings > Play, Auto by default): on a device too slow for 60
  frames a second (reported on a Snapdragon 685 phone: sound and picture
  stuttering), only 1 picture in 2, or 1 in 3, is drawn, so the game keeps its
  full speed and the sound plays without gaps. The skipped pictures are not
  drawn at all (no VDP1 sprites, no VDP2 layers, no screen update): about half
  of the emulation work of a frame, plus the screen drawing. The drawn ones are
  identical to the normal ones. It switches back to every picture when
  the device keeps up again. The power saver's half frame rate now saves the
  sprite drawing as well.

## 1.5.10 - 2026-12-09

- Infinite helicopter: the flying speed (1.5x / 2x / 3x) works again with Run-ahead
  on. Run-ahead goes back a frame every frame, and that made the cheat forget
  Rayman's last move, so the helicopter flew sideways at the game's speed, the
  super helicopter got no boost at all and the helicopter no longer held its
  height. The cheats now go back with the game.
- Infinite helicopter: the speed applies in every direction. Down now sinks the
  helicopter faster (3, 6 or 9 px a frame at 1x, 2x, 3x; it was always the
  game's 1 px), and the super helicopter sinks faster as well as climbing faster.

## 1.5.9 - 2026-12-09

- Infinite helicopter: the flying speed (1.5x / 2x / 3x) now also speeds up the
  Musician's super helicopter, sideways and when climbing. Before, only the normal
  helicopter flew faster, so in the levels where Rayman has the super helicopter
  only Up and Down seemed to change. The sideways boost now multiplies the move the
  game has actually made in the frame, so a wall that stops Rayman stops it too.

## 1.5.8 - 2026-12-09

- Touch controls: the D-pad is fixed again by default (the floating one stays in
  Settings > Touch controls > Floating D-pad). It reacts sooner: a smaller dead
  centre, and a thumb up to almost twice its size away from it still steers it.
  Left and right get wider sectors than the diagonals, so running no longer slips
  into crouching, and a thumb on the border between two directions keeps the one it
  had instead of flickering between them.
- New cheat, God mode: enemies, their shots, thorns and spikes no longer hurt
  Rayman (no hit point lost, no knock back, no blinking). Falling into a pit or
  into water, or leaving the screen, still costs a life.
- New cheat, Walk through walls: the solid blocks just around Rayman, above his
  feet, open up while he is there and close again behind him. He walks and jumps
  through walls and ceilings, and floors still hold him.

## 1.5.7 - 2026-12-08

- Touch controls: the six action buttons are back in two rows, X Y Z over A B C as
  on the Saturn pad, instead of a ring. A thumb between two buttons presses the
  nearest one and slides from one to the next.
- Touch controls: floating D-pad. A thumb put down anywhere in the left part of the
  screen becomes the D-pad's centre, and a thumb that slides past the pad's edge
  drags it along, as in phone games. Lifted, the pad goes back to its place,
  dimmed. Settings > Touch controls > Floating D-pad switches it off.

## 1.5.6 - 2026-12-08

- New cheat, Screen follows Rayman: the screen moves with Rayman, so leaving it
  never costs a life. The game's camera only follows him up while he rises with
  his own speed, so the infinite helicopter could carry him out of the top of the
  screen, where the game takes a life. It also holds when the screen scrolls on
  its own. In normal play it changes nothing: it only steps in near the edges.
- New cheat, Safe spikes: spikes no longer kill (they become floors Rayman can
  stand on and jump or fly up through) and thorn blocks no longer hurt (he goes
  through them). Turned off, the level's blocks are put back.

## 1.5.5 - 2026-12-08

- Minimap: on a long, low map (the Bzzit flights are 9600 x 256 pixels) it was a
  thin strip about 40 pixels high on a phone, easy to miss. It now takes at least
  16% of the picture's height and shows fewer screens around Rayman instead.
- Minimap: a map that cannot be drawn whole now shows its explored map instead of
  no minimap at all.

## 1.5.4 - 2026-12-08

- Level maps: some maps were never drawn whole and only showed the parts already
  explored (Moskito's Nest, Betilla's map in Anguish Lagoon, some returns to the
  Swamps of Forgetfulness). The game's camera variables follow the scroll of the
  block layer, which is a ring the blocks are written into, and in those maps the
  screen is somewhere else in the level: 64 pixels to the right in Moskito's Nest,
  thousands of pixels away after some doors and lost lives. The mapper now finds
  where the screen really is by matching the blocks on screen against the level's
  block map, first near the camera and then near Rayman, to the pixel. It keeps
  checking while the map is shown, so the screen frame on the map page stays on
  the right spot.

## 1.5.3 - 2026-12-08

- Level maps: a map entered straight from another one (the Bzzit flight going on
  to Betilla, the first Swamps map going on to the second) could be drawn whole
  from the map before it. The game reads the new map's file a while before it
  replaces the old map in memory, and the map was drawn in between, so the map page
  showed the wrong level. Whole maps are now drawn only once the game's block map
  has changed; the same goes for the state kept at the start of each map. Whole
  maps saved by older versions are dropped once (any of them could be such a copy)
  and drawn again on the next visit; explored maps stay.
- Sound: left and right were swapped. The SCSP pan bit was read the wrong way
  round, for the CD music and for every sound effect; Rayman sets the CD channels so
  that only the right way keeps each on its own side.
- Sound: no more stutters on a PC that is a little slow or busy. The playback rate
  correction left the sound queue almost empty when the PC drew a little under
  59.94 frames a second (0.4% was measured), so any late frame ran it dry. The
  correction now takes up such a steady difference, the queue is filled at once
  after it runs dry, and it keeps up to 100 ms ahead on a PC that hitches.

## 1.5.2 - 2026-12-07

- All powers no longer blocks the game. At the exit of the map before one of
  Betilla's maps, Rayman (USA) checks whether he already has the power she gives
  there and, if so, goes back to the world map without her map; only her map's exit
  opens the next part of the world map. With the cheat on (or a save made with it),
  The Swamps of Forgetfulness never opened after the Bzzit ride in Anguish Lagoon,
  and Gong Heights and Eraser Plains would not open either. Until her map has opened
  the way, the map before hers now takes that power away and on hers only Betilla
  gives it, as in a normal game; everywhere else the cheat keeps every power. This
  also works with the cheat turned off, for saves that already have the powers.
- `TM_POKE_UNTIL=frame` (research): stop the `TM_POKE` writes at that frame.

## 1.5.1 - 2026-12-07

- World map: the black frame around it (the binoculars around Rayman, with the
  world and level names on black) was see-through, so the map showed around a black
  box. A sprite dot whose colour bits are 0 is now transparent only when the whole
  word is 0; with its priority bits set it shows colour 0, as the Saturn does. Only
  the world map changed among the boot, menus and the first level.

## 1.5.0 - 2026-12-07

Progress, times, a way back to the start of a map, and an arrow to the next cage.

- Restart map: **F6** (or a controller button bound in Controls), holding the touch
  **LOAD** button for 0.6 s (a green ring fills around it), or *Restart this map* on
  Home goes back to the start of the map being played, from its kept start.
- Arrow to the nearest closed cage: while a map still has a cage to open, an arrow
  at the edge of the picture points to the nearest one and says how many screens
  away it is; on screen, the cage gets a pulsing ring. Settings > Display turns it off.
- Progress tab on the map page: cages, 1-ups taken, maps visited and finished, and
  deaths, for the whole game and per level (a level opens into its maps, each with
  *Play from its start*). A message says when the last cage of a level is opened.
- The start of each map is listed on the Save states page, with its picture, in the
  order of the world; a click asks, then plays from there.
- Map timer: each visit to a map is timed in game time (pauses and the menu do not
  count). It is finished when the game goes straight on to the next map, or leaves
  the map at its exit sign. Best time, last time, finishes and deaths of every map
  are kept in `saves/stats.txt` and shown on the map page, Home and the Progress
  tab. A run that used rewind or a save state is timed but is not a best time;
  *Restart map* starts a clean one. Settings > Display > *Map timer* shows the clock
  at the top of the picture and a message at the end of each map.
- Power saver: *Half frame rate* (Settings > Play: Never, When very hot, With the
  saver). When very hot (46 °C, or Android saying the heat is severe, until back
  under 43 °C) every other frame is emulated but not drawn: 30 pictures a second,
  the game keeps its speed and sound. The FPS counter shows ECO ½.

## 1.4.0 - 2026-12-07

The start of each map, more markers, and a power saver for phones.

- Start of each map: entering a map (from the world map, a menu or the map before
  it; not a reload after a lost life, nor a state load) keeps a state of it once it
  has loaded, in `saves/states/maps/<map>.tms`, one per map, replaced each time.
  The map page has *Play from the start of this map* (it asks first), also for a
  map opened from the world map, whose picture then has a green play badge.
  Settings > Save states turns it off, shows how much room they take and deletes them.
- Save states are packed with a small LZ codec of our own (core/lz, with tests): a
  5 MB state takes about 1.6 MB and loads in a few milliseconds. A checksum guards
  them. States from older versions still load. The map starts are packed and
  written on another thread, so the game does not stutter.
- More markers on the map page and the minimap: 1-ups (the ones already taken are
  left out, from the game's own bits), power-ups (small and big) and golden fists,
  read from the level files. Each kind has a switch: tap its name in the list under
  the map title, or Settings > Display.
- Android power saver (Settings > Play: Off, When hot, Always): from 43 C of
  battery, or when Android reports the phone heating up, run-ahead is turned off and
  the Sharp filter replaces the heavier ones until it is back under 40 C. Your own
  settings are left as they are. The FPS counter shows the temperature, with ECO
  while the saver is on.
- `--input` (scripted pad presses, for tests) now also works with a window.

## 1.3.3 - 2026-12-07

- Map page on a phone: the page could still end up scrolled under its title, with
  the Level map / World map tabs and the Minimap switch out of reach (ImGui scrolled
  it to show a tapped item, and a few pixels of the page did not fit). The page is
  now pinned to the top and sized to fit; the information above the map, the map
  and the world list scroll on their own.

## 1.3.2 - 2026-12-07

Cages opened a moment ago.

- A cage broken in the map being played now shows as opened at once, on the map
  page, its chips and the minimap. The tracker read only the bits the game keeps per
  map, which did not show a cage just broken; it now also reads the cage objects of
  the current map (a broken cage has no hit points left and comes back broken).
- The level's count is the larger of the game's own counter and the cages seen open.

## 1.3.1 - 2026-12-07

The map page on a phone.

- The map page no longer gets stuck half scrolled on a phone, with its tabs out of
  reach: the information above the map (title, cages, landmarks) now scrolls on its
  own when it does not fit, and the map always keeps the rest of the page.
- Zoom buttons on the map (-, +, Fit) and a Rayman button that centres the map on
  him: a touch screen had no way to zoom.
- A Minimap switch next to the Level map / World map tabs.
- The "not drawn yet" tooltip of a cage chip no longer stays on screen after a tap.

## 1.3.0 - 2026-12-07

Landmarks on the maps, and the minimap on a key.

- The level map and the minimap mark the photographers (checkpoints), the magician
  who opens a bonus level and the exit sign at the end of each map, read from the
  disc's level files like the cages (Candy Chateau included). The map page lists
  the kinds found in the map shown, with a tooltip on each marker.
- Minimap on / off while playing: N on the keyboard (a new Minimap action, which a
  controller button can be bound to in Controls), or hold the touch MAP button for
  half a second (a ring fills while it is held; a short tap still opens the map).
  A message says which way it went, and the choice is saved.
- The minimap hides while the game's picture is off (loading).
- Checked: on a map wider than the corner the minimap follows Rayman and scrolls
  with him (TM_MINIMAP_SCREENS sets how many screens it shows, for tests).

## 1.2.0 - 2026-12-07

A live minimap while playing.

- Minimap: the whole map of the level being played in the top right corner of the
  picture, under the game's own counters, with Rayman's position updated every
  frame, the camera frame (the part of the level on screen) and the map's Electoon
  cages (closed ones pulse), plus the level's cage count under it. A map too long
  for the corner shows about five screens around Rayman and follows him. A click,
  or a tap on Android, opens the map page.
- Settings > Display: Minimap (on by default) and its size (small, medium, large).

## 1.1.0 - 2026-12-07

Whole level maps, an Electoon cage tracker, a map button on the touch controls.

- The level map is complete from the start: a moment after a level map begins, the
  whole map is drawn at once from the game's own block map, with the tiles the
  video chip already holds for it, and checked against the screen. Maps saved by
  older versions (drawn as you explored) are replaced the next time you enter them.
- Electoon cages: the map page shows the six cages of the level being played, how
  many are opened and one chip per cage with the map of the level it is in and
  where in it ("Map 3: right, top"). A tap on a chip opens that map centred on the
  cage. On the map, closed cages pulse in yellow and opened ones have a green tick.
  The world map shows the total (out of 102), each level's count and, on every map
  thumbnail, the cages in that map. Positions come from the disc's level files and
  progress from the game's memory, so the count follows the game, saves included.
- The camera frame and Rayman's marker on the map now use the game's own camera and
  Rayman's position, so they sit exactly where they are on screen.
- Touch controls: a MAP button after quick load opens the map (Settings > Touch
  controls > Map button turns it off; the layout editor moves it).
- Run-ahead turns itself off, with a message, when most frames of a few seconds
  take longer than a frame to run: on a slow phone it would slow the game down.
- CI: the build workflow can be run again by hand for a tag (it creates the release,
  or replaces its Windows zip), uses the Node 24 versions of its actions and sets
  up the MSVC tools itself.
- VDP2: single patterns of a cell layer can be looked up and drawn on their own
  (for the whole-level map), with a unit test against the layer renderer.

## 1.0.1 - 2026-12-07

Clear feedback from the quick save and quick load buttons.

- Android: after a tap the button itself shows how it went: green with a tick for
  a save, blue with a tick for a load, red with a cross when it failed (an empty
  slot, a write error), with a ring spreading out; the phone gives a firm buzz
  (a long, softer one on failure) when Vibration is on.
- The round badge with the slot number looked like a notification that never went
  away. It is replaced by "SAVE 1" / "LOAD 1" under the buttons, and the load
  button is dimmed while its slot is empty.

## 1.0.0 - 2026-12-07

ThunderMan leaves pre-release: rewind, run-ahead, vibration on hits, screenshots,
and more of the VDP2's display features.

- Rewind: hold Backspace, the left stick press or the new touch button (top right,
  two arrows pointing back) and the game runs backwards, twice as fast, up to 20
  seconds (10, 20, 40 or 60 in Settings > Play). Release it and play goes on from
  that moment. The states are kept as differences from one another (0.1 to 0.2
  MB each while playing; 20 seconds take about 85 MB), inside a fixed memory budget.
- Run-ahead (Settings > Play, off by default): the picture is the frame the game
  would draw next with the buttons held now, then the machine rolls back. One
  frame less input lag, for about two and a half times the work per frame.
- Vibration on hits (Settings > Play): a short buzz when Rayman loses a hit point,
  a long one when he loses a life, on the controller (rumble) or the phone.
- Screenshots: F12, a bindable controller button, or *Screenshot* on the in-game
  menu's Home page. A PNG of the game picture in `saves/screenshots`; on Android
  also in the gallery (Pictures/ThunderMan).
- The resume point is also refreshed every 5 minutes of play, so a crash or Android
  closing the app loses little.
- Touch controls: the D-pad, the six buttons and the small buttons (L, R, START,
  corner buttons) each have their own size slider, on top of the overall size.
  The rewind button can be moved in the layout editor or turned off.
- VDP2: windows (two rectangles, line windows and the sprite window, per layer and
  for colour calculation, with AND/OR logic), normal and MSB sprite shadows, and
  mosaic. Rayman's menus and the levels tested do not turn them on, so the picture
  there is unchanged (checked frame by frame against 0.8.5); new unit tests cover
  them.
- Releases are no longer marked as pre-releases.

## 0.8.5 - 2026-12-07

Quick save and quick load on the touch screen.

- Android: two new round buttons next to Menu, in the top-left corner. The floppy
  disk saves a state and the turning arrow loads it back, in one tap, while
  playing; a badge shows the slot they use and a message confirms each one.
- Settings > Touch controls: *Quick save / load* turns the buttons on or off, and
  *Quick slot* picks their slot (1 to 8, the same as Save states). Both buttons
  can be moved in the layout editor.

## 0.8.4 - 2026-12-07

Calmer, steadier scrolling in the menu.

- Touch (Android): a swipe moves the list exactly with the finger; a slow drag stops
  where the finger lifts. Only a real flick keeps the list gliding, and the glide is
  limited (under half a screen) and slows down smoothly. Its speed is measured over
  the last tenth of a second of the swipe, so bursts of touch events no longer
  throw the list from one end to the other. A tap on a gliding list stops it
  without pressing what is under the finger.
- Mouse wheel (Windows): every notch scrolls the same short distance, glided over
  a few frames instead of ImGui's big jumps; fast turns add up to at most six
  notches. The map keeps the wheel for its zoom.

## 0.8.3 - 2026-12-07

Jump cheats fixed in levels played high up, and the Dream Forest background.

- Super jump, double jump and infinite helicopter: in levels where Rayman plays near
  the top of the map (the Dream Forest, for one), every jump stopped dead as soon as
  it started and the helicopter could not climb. The limit that keeps boosted jumps
  inside the level was far too low; it is now the real top of the map, just short of
  where the game counts Rayman as gone.
- Picture: VDP2 vertical cell scroll is emulated (each 8-dot column of a background
  scrolls up and down on its own). The Dream Forest builds its background parallax
  with it; it showed hard vertical cuts with pieces of scenery out of place.

## 0.8.2 - 2026-12-07

In-app updates on Android.

- Android: at start, ThunderMan looks for a newer version on the GitHub releases. When
  there is one, a card on Home shows what is new with a *Download and install*
  button (or *Later*); the download shows its progress, is checked against the
  release's SHA-256 file, and Android's installer asks to confirm the update. Saves
  and settings stay.
- About > Updates: check for a new version by hand and see where the update stands.
- The first time, Android asks to allow ThunderMan to install apps; the update goes
  on once it is allowed. The update check is the only thing that goes online.
- The first update in the app is the one after 0.8.2: 0.8.1 and older have to be
  updated by hand once.

## 0.8.1 - 2026-12-07

Faster infinite helicopter.

- Infinite helicopter: flying speed choice 1x / 1.5x (default) / 2x / 3x, applied to
  sideways flight and to climbing and sinking. 1x is the game's own speed.
- Infinite helicopter: started while Rayman is still going up, it no longer stops the
  jump dead; the rise carries on and slows down like a jump, then the height is held.

## 0.8.0 - 2026-12-07

New touch controls, touch that works in the menu, a redesigned launcher and an About page.

- Touch in the menu (Android): a tap is a click, a vertical swipe scrolls the page or
  list under the finger (with momentum), a sideways drag or a long press moves sliders
  and the map. Fingers no longer go through SDL's mouse emulation, so nothing stays
  pressed and lists scroll from anywhere.
- New on-screen controls:
  - Round D-pad with eight directions; the thumb slides between them without lifting.
  - Six action buttons in a ring, each in its own colour: Y (12 o'clock), Z, C, B,
    A, X. Several can be held at once, together with the D-pad.
  - L and R above the two clusters, START in a strip under the picture, Menu in the
    top-left corner, picture mode and fast forward in the top-right corner.
  - Glass look with violet and blue lit rims and a press animation, drawn at any
    resolution.
- The picture sits between the controls and keeps its aspect ratio (4:3, square
  pixels or stretch); no control covers it. The top-right button switches to a
  full-screen picture with the controls on top. Display cutouts are avoided.
- Settings > Touch controls: show or hide, hide while a controller is in use, picture
  placement, size, opacity, lighting, height, vibration, a layout editor (drag each
  control) and Restore default. Everything is saved for the next session.
- The Menu button opens the menu over the game. Fingers are released when the app
  goes to the background, the menu opens or a controller takes over.
- Launcher redesign on Windows and Android: violet/blue glass theme, sidebar with
  icons, status chips, disc and last-session cards, animated backdrop, lit Play button.
- About page: version, source code and releases links, the developer and
  AR Software Development.
- New app icon on Android and on the Windows program (`ThunderMan.exe`).
- Desktop development hooks: `TM_TOUCH_SIM` (the mouse plays a finger),
  `TM_UI_EVENTS` (scripted fingers), `TM_TOUCH_LOG`, `TM_UI_EDIT_AT`, `TM_UI_WINDOW`,
  `TM_SAFE_INSETS`.

## 0.7.0 - 2026-12-07

Android version.

- Android APK (arm64, Android 8.0 or newer) built with Gradle from the same code:
  same menu, options, cheats, save states and maps.
- Touch controls: D-pad, A B C, X Y Z, L R and Start, plus MENU and fast forward
  buttons. Fingers can slide between buttons or press two at once. Size and opacity
  settings; they hide while a controller is in use. Bluetooth/USB controllers work.
- Built-in disc browser (Android has no desktop file dialog): asks for access to
  files once, then lists folders and `.cue` files.
- The Back button opens and closes the menu. Leaving the app pauses the game and
  keeps a resume point.
- The menu is larger on phones and pages scroll with a finger.
- CMake: cross builds take a native `m68kmake` (`TM_M68KMAKE`).

## 0.6.0 - 2026-12-07

New cheats, a real infinite health cheat, and about twice the emulation speed.

- Cheats:
  - **Golden fist**: every punch throws the golden fist.
  - **Infinite helicopter**: the helicopter never runs out and holds its height;
    Up climbs, Down sinks.
  - **Double jump**: a second jump in the air. With the helicopter power, the press
    after that starts the helicopter.
  - Super jump has a 1.2x choice (now 1.2x / 1.5x / 2x / 3x). Boosted jumps stop at
    the top of the level instead of carrying Rayman off screen.
- Infinite health fixed: 0.5 only kept the hit-point display full. Hits now still
  knock Rayman back but never take a hit point away.
- Speed: emulation takes about half the time per frame (VDP2 tile lookup without
  divisions, and both SH-2s skip their idle wait loops). This removes the stutter
  seen with every renderer, Vulkan included. The picture is unchanged.
- Maps: the level layer is copied less often and only when it matches the picture
  on screen, so fades and deaths no longer leave stale tiles on the map.
- Headless development hooks: `TM_WATCH`, `TM_TRACE_WRITES`, `TM_PC_HIST`,
  `TM_PROF`, `TM_DUMP_LOW`, `TM_MAP_LEVEL`, `TM_MAP_DEBUG`.

## 0.5.0 - 2026-12-07

GPU shader filters, save states, level and world maps, more cheats.

- GPU filters: xBR (level 2), AMD FSR 1 (EASU upscaling + RCAS sharpening, with a
  sharpness setting) and CRT (scanlines + aperture mask, with a mask strength
  setting). They run as Vulkan shaders through SDL's GPU renderer, which is now the
  default renderer ("gpu"); 0.4 settings that used "vulkan" move to it. Without
  Vulkan the picture falls back to sharp bilinear.
- Save states: the whole machine (both SH-2s, SCU, SMPC, CD block, VDP1, VDP2, SCSP
  and the 68000) is saved and restored exactly. 8 slots with pictures on the new
  Save states page, F5 / F9 to save / load the current slot.
- Resume point: leaving a game stores the exact moment; Home then offers
  **Continue**, which boots the disc and puts you back there. Can be turned off.
- Maps: the level map is drawn from the game's background layer while you play
  (zoom, pan, camera rectangle and a Rayman marker); the world map groups every
  level seen so far by world. M opens it. Maps are kept as PNG files in
  `saves\maps`.
- Cheats: **All powers** (telescopic fist, hanging on ledges, swinging from rings,
  helicopter hair, running, from the start and kept for good) and a 1.5x choice for
  super jump (now 1.5x / 2x / 3x take-off speed).
- Controls: Rayman punches with Saturn **B**, not A. The default Xbox layout now puts
  punch on X and Saturn A (action, e.g. planting a seed) on B; 0.4 settings that
  still had the old default are swapped automatically. Labels fixed.
- New hotkeys can be rebound for keyboard and controller: save state, load state,
  map.
- Headless development hooks: `TM_STATE_TEST`, `TM_LOAD_STATE`, `TM_SAVE_STATE`,
  `TM_MAP_DIR`, `TM_TRACE_FILES`, `TM_POKE`, `TM_SCAN`, `TM_TRACE_READS`.

## 0.4.0 - 2026-12-07

Launcher and in-game menu, Xbox controller support, cheats and picture options.

- Launcher: ThunderMan now opens on a menu instead of starting the game straight
  away. Pages: Home (disc, last session, Play), Settings, Controls, Saves and Cheats.
  The same menu opens during play with Esc or the controller's View button; the game
  pauses while it is open. `--play` skips the launcher.
- Controls: every Saturn button and the Menu / Fast forward hotkeys can be rebound
  for the keyboard and for the controller. Xbox controllers (USB, Bluetooth, wireless
  adapter) are detected automatically and can drive the menu (LB/RB switch pages).
  Default Xbox layout for Rayman: A jumps (Saturn C), X punches (Saturn A).
- Cheats for Rayman (USA) T-17701G: infinite lives, infinite health and super jump
  (about 2.5x or 5x higher). They patch the game's own variables each frame and stay
  off for any other disc.
- Saves: lists the saves in the internal backup memory, deletes single saves, and
  makes or restores backups of the whole memory (a backup is always made before a
  delete or restore).
- Graphics: Vulkan renderer by default (Direct3D 12, Direct3D 11 and OpenGL can be
  chosen, and ThunderMan falls back automatically when one is unavailable).
  Upscaling filters: pixel, bilinear, sharp bilinear (new default), and the Scale2x,
  Scale3x and Scale4x pixel-art upscalers. Aspect ratio 4:3 / square pixels / stretch,
  integer scaling, CRT-style scanlines, VSync, FPS counter, window size 1x-6x and
  borderless fullscreen.
- Audio: master and music (CD audio) volume. Emulation: CD speed 1x/2x/4x.
- Settings, bindings, cheats and last-session statistics are kept in
  `thunderman.ini` next to `ThunderMan.exe`, and saves in the `saves` folder next to
  it (both used to follow the working folder).
- Dear ImGui (MIT) added for the menu.

## 0.3.1 - 2026-12-06

- SCSP key on/off is now edge-triggered per slot. KYONEX applies to all 32 slots, and
  a one-shot sample that reached its end used to be replayed whenever the driver keyed
  on a different slot. This caused the glitchy, doubled footstep sounds. In a test run
  through the first level, clipped samples in the 80-90 s section fell from 49 to 1.
- Headless debugging aids: `TM_MUTE_CDDA` (record sound effects without CD music),
  `TM_DUMP_SOUND_RAM`, and a key-on counter in the SCSP statistics.

## 0.3.0 - 2026-12-06

Accuracy fixes for the graphics and sound problems seen in the first levels.

- VDP2: per-line zoom from the line-scroll table was read 256x too small, so layers
  using line scroll (the in-level far background) stretched one or two source pixels
  across each line. This caused the horizontal streaks and the vertical seam in the
  background. Per-line zoom now uses the correct 16.16 layout.
- Audio clock: the core now generates sound on the same 59.94 Hz clock the window is
  paced to. Before, it produced about 44,056 samples per second for a 44,100 Hz device,
  which slowly underran and crackled.
- CD-DA: two sectors are buffered before playback starts, so the 75 Hz sector
  boundaries no longer leave gaps (about 3 underruns in 90 s of play, all at track
  ends, versus continuous gaps before).
- SDL audio: the playback rate is adjusted by up to 0.5% to keep about four frames
  queued, instead of dropping audio when the queue grew.
- SCSP effect DSP: 128-step microprogram, TEMP/MEMS/MIXS/EFREG, ring buffer in sound
  RAM with the DSP float format, slot effect sends (ISEL/IMXL) and effect outputs
  (EFSDL/EFPAN). CD-DA now enters through the DSP's EXTS inputs every sample.
  Rayman did not load a DSP program in the parts tested, so this is in place for
  later use and did not change the output there.
- Headless tools: `--input` (scripted pad presses by frame), `--dump-at` (dump several
  frames), `--dump-audio` (record the sound output to WAV), and SCSP statistics.

## 0.2.0 - 2026-12-06

Sound hardware, and the game now gets through start-up and draws its first screens.

- 68EC000 sound CPU, using the Musashi core (MIT), running at 11.2896 MHz in step
  with the SCSP sample clock. Started and stopped through SMPC SNDON/SNDOFF.
- SCSP: 512 KB sound RAM, full register file, timers A/B/C, 68000 and main-CPU
  interrupt logic (SCU sound request), SCSP DMA, and 32-slot PCM synthesis: 8/16-bit
  samples, loop modes, pitch, ADSR envelope, total level, FM through the sound stack,
  pitch/amplitude LFO, noise, direct output with pan and master volume.
- CD-DA is now mixed through the SCSP external inputs (EFSDL/EFPAN of slots 16/17),
  and the SDL frontend plays the SCSP output.
- HLE BIOS fix: SYS_SETUINT now registers user handlers with the BIOS interrupt
  dispatcher, and SYS_SETSINT writes raw vectors. They were swapped, so the game's
  VBlank handlers never ran correctly.
- CD block fix: subcode-Q updates (HIRQ.SCDQ) are now raised at 75 Hz while a disc
  is spinning, even when the host polls the drive status continuously.
- `--dump-regs` headless diagnostic for VDP1/VDP2 state.
- Third-party licence files are now shipped in the release zip.

Known state: the game boots, loads its data and renders its start-up screens. The
SCSP effect DSP (reverb), VDP2 rotation layers and windows are not emulated yet,
and gameplay has not been verified.

## 0.1.0 - 2026-12-06

First public pre-alpha: the runtime foundation.

- SH-2 interpreter for both CPUs with the full instruction set, delay slots,
  exceptions and interrupts. On-chip DIVU, FRT, DMAC, INTC, WDT and BSC.
- High-level BIOS: boots IP.BIN and the first-read program from the disc, sets up the
  vector table and dispatches SCU interrupts. Implements system services (SETUINT,
  SETSINT, CHGSCUIM, ...) and the backup-memory library, with saves stored in
  `saves/backup_internal.tmbk`.
- CD block emulation: the full command set used by GFS, buffer partitions and filters,
  the built-in ISO9660 file system, TOC and subcode, and CD-DA audio output.
- SCU (interrupts, direct and indirect DMA, timers), SMPC (INTBACK pad reading, RTC,
  slave/sound CPU control).
- Software VDP1 (all drawing commands, colour calculation, double buffering) and
  VDP2 (NBG0-3 cell and bitmap modes, scroll, zoom, line scroll, priorities,
  colour calculation and colour offset).
- SDL3 frontend: window, keyboard and gamepad input, CD-DA audio, frame pacing.
- Tools: CUE/BIN ISO extractor and SH-2 disassembler.

Known state: the game boots and reads its file system, then waits for the 68000
sound driver, which is not emulated yet.
