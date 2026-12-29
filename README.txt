JARKINS for Tekken 3 Expanded - ALPHA 0.4.2
==========================================

An add-on for Tekken 3 Expanded. This alpha ships three finished mods and
nothing else: Jarkins Lab (the Input Display, the Damage Readouts and HUD
Colours, plus four switches that change the fight itself), Skin Mods (costume
packs for the stock fighters and for the guest characters, each listed in the
select screen's costume gallery), and Selector Costume Names (costume names on
every row of TMST's Skin Selector panel). It installs the same way TMST does -
drag its folder into the Expanded's own addons folder - and sits beside TMST
(or any other add-on) without touching it.

ALPHA: an early build for people who want to try it and say what breaks. No disc
image, BIOS or ROM is included.

INSTALL (three steps)
---------------------
  1. Put the  jarkins  folder into TEKKEN 3 EXPANDED'S OWN "addons" folder, so
     it lands at  addons\jarkins . Two ways to get it there:

       From Git. This repository's root is the folder itself, so a clone goes
       straight in. Run this inside the Expanded's folder:

           git clone https://github.com/Jarkins556/Jarkins-Add-Ons-for-Tekken-3-Expanded.git addons/jarkins

       From the release zip. Extract it: you get one folder,  jarkins , and
       this file is inside it. Drag that whole folder into  addons .

     Not into another add-on's folder (addons\tmst, say), not into the
     Expanded's root, not into mods\. Every add-on lives in that folder side by
     side, one folder each, read from its own addon.cmake. Do not rename the
     folder: a folder with another name is refused, and a clone that is given
     no name of its own takes the repository's name.

         <Tekken 3 Expanded>\addons\jarkins\     <- the add-on goes here

     TMST is not needed: this add-on builds on its own, and if TMST is
     installed it just sits in its own folder next to this one and is left
     alone.

  2. Open the  jarkins  folder and double-click  "Setup Jarkins.cmd".
     It checks it is in the right place, then opens the add-on's own setup
     window - the same kind TMST's setup has. Click  Install & play : it builds
     the game with the add-on in (a few minutes the first time; your mod settings
     and game data stay), then offers  Play , which opens the launcher.

  3. Then: Launcher -> Mods -> Jarkins, tick what you want, restart the game
     after toggling (the mods read their switches at launch).

  The Expanded must be set up once before this: without its .setup folder the
  file says so and asks you to run the Expanded's own "Setup Tekken 3.cmd"
  first. That file's  Update & play  builds whatever is in addons\ too, so it
  is an alternative to this one; "Setup Jarkins.cmd" copies nothing into the
  game - it is the same build, in the add-on's own window. It also changes the
  Expanded's own files the first time, because the mods need them (WHAT YOU
  NEED, below): one line in game.toml, and the game's source, which it patches
  and completes from the  core-src\  folder.

WHAT IS IN IT (only what is finished)
-------------------------------------
  Jarkins Lab  Jarkins / Lab    Input Display - the last few inputs along the
                                bottom of Practice, in the move list's notation.
                                Damage Readouts - the combo counter, its damage
                                and the exact health left, in real matches.

               Jarkins / HUD    HUD Colours - the fight's own HUD repainted in
               Colours          colours you pick: the health bars (fill, drained
                                part and frame), the round timer, the centred
                                messages, the round pips, the Team Battle
                                figures, the name plates, the mode name, the
                                stage line, the wins counter, the placement and
                                credits, and the GAME OVER line. Fifteen
                                settings, each its own colour, or "Every setting
                                at once" for the whole HUD in one pick. A
                                setting on "The game's own" stays exactly as
                                the game drew it.

               Jarkins / Fun    Four switches, each off until you turn it on:
               Toggles          1-hit K.O., damage multiplier, health multiplier
                                and turbo. They act only while a fight is being
                                drawn; menus, movies and the results screen are
                                the game's own.

  Skin Mods     Jarkins / Skin  One switch per costume pack, for the stock fighters
                Mods             and the guest characters alike.

                               Stock fighters:
                                 Jin        BLUE & BLACK, DEVIL JIN,
                                            RED FLAME STORM, TIGER SCHOOL
                                 Julia      CHEIF'S CHEIF, PINK & BLACK,
                                            ARTIC CAMO, WILDFIRE CAMO
                                 King       BLACK & RED
                                 Xiaoyu     RED FLAME STORM, TIGER SCHOOL
                                 Yoshimitsu CRIMSON ONI, FROST WRAITH,
                                            SAKURA DUELIST, AMETHYST REGENT,
                                            CRIMSON JUDGE, GLACIER PALADIN,
                                            HIEROPHANT GREEN, IMPERIAL DRAGON,
                                            IVORY CRUSADER, MIDNIGHT TEMPLAR,
                                            ROYAL PALADIN, SUNBURST CHAMPION

                               Guest characters:
                                 Kazuya     CHECKERED SUIT, DEVIL KAZUYA,
                                            BLACK DEVIL, JOKER 2019
                                 Devil      RED DEMON, BLUE DEMON, BONE DEMON,
                                            HUMAN
                                 Angel      RUBY & GOLD, SAPPHIRE & SILVER,
                                            DARK ANGEL, GOO ANGEL, UNKNOWN
                                 Roger      GREY KANGAROO
                                 Alex       BLUE RAPTOR
                                 Tetsujin   RAINBOW

                               Every pack ships switched on, and so do the two
                               readouts, HUD Colours and Selector Costume Names;
                               the four Fun Toggles start off. Two packs of one
                               costume cannot both be worn, so for the five
                               costumes two packs share the add-on names the one
                               the launch shows: Angel P2 SAPPHIRE & SILVER,
                               Angel P3 UNKNOWN, Kazuya P2 JOKER 2019, Kazuya P3
                               DEVIL KAZUYA, Devil P3 HUMAN. Where the game
                               already has its own copy of that costume (Kazuya's
                               P2 import) the imported one is what you see.

                               A stock pack repaints one costume of one fighter; a
                               guest pack supplies the costume's model, so a guest
                               wears it where those guest costumes exist - the
                               pack's own TTT1 imports - and a guest with only one
                               costume takes one pack at a time. Every pack also
                               carries its card for the select screen's costume
                               gallery (hold L1 there), so it lists as an EXTRA
                               COSTUME - never as an ORIGINAL one, so the stock
                               costumes stay as they were. Enabling a pack and
                               picking its card is what puts it on the fighter;
                               restart after toggling.

                               The guest packs also answer to a key at that
                               select screen, pressed while the guest is under
                               the cursor: Kazuya Start DEVIL KAZUYA; Devil Start
                               HUMAN; Angel cross or circle DARK ANGEL and
                               Start UNKNOWN; Roger, Alex and Tetsujin cross
                               or circle their P2 pack. A key is the same pack
                               as its card, and square and triangle are the
                               game's own on those three. The cards with no key
                               are the gallery's only: Kazuya CHECKERED SUIT,
                               BLACK DEVIL and JOKER 2019, Devil RED DEMON and
                               BLUE DEMON, Angel RUBY & GOLD and SAPPHIRE &
                               SILVER, and Devil's BONE DEMON and Angel's GOO
                               ANGEL never had one.

  Selector      Jarkins / Skin   Costume Names - on TMST's Skin Selector panel,
  Costume Names Mods             every row shows its costume name instead of
                                 "EXTRA 1", "T3 1", "TTT 1" or "LEGACY 1".
                                 EXTRA rows show the outfit's gallery name: the
                                 stock skins by their catalog names (CHERRY
                                 BLOSSOM, JESSICA RABBIT ...) and the Jarkins
                                 packs' cards by their gallery titles (SUNBURST
                                 CHAMPION, BLUE & BLACK ...). T3, TTT and LEGACY
                                 rows show their names from the add-on's
                                 selector-names.txt (CLASSIC FLAME, JADE KUNG FU
                                 ...); the LEGACY names often say which Tekken
                                 the costume is from or CUSTOM. A trailing P tag
                                 is cut from a card title ("HUMAN P3" reads
                                 HUMAN), "&" reads AND, and characters the
                                 panel's font has no glyph for are left out with
                                 no gap (0 is drawn as O). It works with TMST
                                 1.2.5's Skin Selector. It needs TMST's Skin
                                 Selector package, enabled: without it this
                                 package does not run. Restart after toggling.

  A pack's own files are not in the download. What is, is a patch per pack
  (tools\pack_patches.py and tools\data\pack-patches), and your setup writes them
  back from your own copy of the game before the build stages the packs - so the
  atlases and the guests' models are yours, never shipped. A pack whose files
  cannot be written stops that step, and the add-on is left out of that build:
  the setup log says why.

  Every pack's L1 gallery card and costume name is also on one page: open
  skin-previews.html in the add-on folder in any web browser. It shows the
  approved packs this download carries. Every build refreshes it from the
  gallery cards in the folder, so it stays current when a skin is added.

WHAT CHANGED SINCE 0.4.1
------------------------
  - Skin previews are in the download: skin-previews.html in the add-on folder
    shows every pack's L1 gallery card with its costume name under it, grouped
    by fighter (WHAT IS IN IT, above). It lists the approved packs of this
    download only, and every build refreshes it.
  - Setup now finishes a game copy that a failed 0.4.0 setup left half-patched.
    On Tekken 3 Expanded 1.7.0, 0.4.0 wrote two of its guest hooks into the
    game's own source but not the rest, so the build stopped with "call to
    undeclared function 'tekken3_ttt1_guest_files_changed'". Setup now writes
    this release's core-src\ over that leftover, so the build goes through;
    you do not need to extract Tekken 3 Expanded again.
  - Setup adds the guest costume hook to the catalog only when the game's
    source declares and defines the function it calls. If an older release
    already wrote that hook into a source without the function, setup takes it
    back out. Any other game source is left as it is, and the add-on still
    links.
  - Everything from 0.4.1 is still here: Tekken 3 Expanded 1.7.0 support,
    Selector Costume Names, the skin and guest art fixes, the new guest names
    and the game-file backups (see the 0.4.1 release notes).

NOT IN THIS ALPHA
-----------------
  Unfinished work is kept out of the download, so nothing half-wired shows up in
  the Mods page: the training tools (dummy, combo trials, frame data), replays,
  party modifiers, Theater, the modes packages, the announcer, the jukebox
  package, the MK Stages and MK Music packages and the boot banner all come
  later. What is in the download is the whole add-on: the three mods above, the
  C sources they run, and the window that builds them into the game.

WHAT YOU NEED
-------------
  - Tekken 3 Expanded 1.7.0 or newer (the add-on hook is API 1) - download it
    from  https://github.com/omarma/tekken3-expanded/releases/latest  - already
    set up once: its own "Setup Tekken 3.cmd" run to the end, so .setup\ is
    there and the game has started at least once.
  - TMST is optional and untouched: install it before or after this, in its own
    addons\tmst folder. Nothing here changes TMST. Selector Costume Names needs
    TMST's Skin Selector package (tmst.ui.skin-selector) switched on; nothing
    else in this alpha needs TMST.
  - One line in game.toml, which "Setup Jarkins.cmd" adds for you the first
    time:  mod_function_entry_funcs = ["0x8003D6B0"]  under  [recompiler] .
    0x8003D6B0 is the game's HUD routine; the damage readouts draw at its entry,
    and cannot without it. Adding it makes the game generate again once (a
    minute or two). An Expanded that already has the line - or already had it
    added - is left exactly as it is.
  - The game's own source, which "Setup Jarkins.cmd" writes the first time:
    this download carries the 1.7.0 src\ generation it needs in  core-src\  -
    the hooks live there (the button that picked each fighter and the gallery
    card's model in src\tekken3_native_moves.c, and the guest costume keys in
    src\tekken3_ttt1_mod.c). It is written over a
    copy it knows and no other: the untouched 1.7.0 src\ it was taken from, or
    the one this release already wrote, both digests kept in  core-src\shape.txt .
    An Expanded carrying anything else - a newer one, or one with other
    changes - is left exactly as it is, with a line in the window saying so,
    and the guest keys and the skin packs will not reach that build.
  - Setup keeps a copy of each game file it changes in
    addons\jarkins\workspace\game-backup before it changes it.

UPDATING / UNINSTALLING
-----------------------
  Update: delete  addons\jarkins , drag the new  jarkins  folder in, Update &
  play again. The Mods page keeps your switches (mods\state.toml).

  An install made with Git updates in place: run  git pull  in  addons\jarkins ,
  then  Update & play  again. The Mods page keeps your switches too.

  Uninstall: close the game, delete  addons\jarkins , click Update & play. The
  game is back to what it was; your other add-ons' switches stay. The one line
  in game.toml and the source change stay too and do nothing without the
  add-on: delete the line for a byte-identical game.toml.

  A failed build puts the game files it changed back from workspace\game-backup
  itself. To put them back later, run this in the Expanded's folder (delete
  addons\jarkins afterwards if you are removing the add-on):

      runtime\python\python.exe addons\jarkins\setup\jarkins_install.py --restore

IF SOMETHING GOES WRONG
-----------------------
  - "This folder is not inside Tekken 3 Expanded yet": the jarkins folder is
    not at <Expanded>\addons\jarkins - drag it into the Expanded's own addons
    folder (beside tmst, not inside it) and run the file again.
  - "This copy is inside another add-on's folder": it was dropped into
    addons\tmst (or another add-on) by mistake. Move the jarkins folder up one
    level, to <Expanded>\addons\jarkins.
  - A skin does not change the fighter: the pack's switch has to be on, and its
    card has to be the one you picked in the gallery (hold L1 on the select
    screen) or its guest key the one you pressed there, and the game has to be
    restarted after either one. Two packs of the same
    costume cannot be worn together - each takes one. A guest pack brings that
    guest's model and textures with it, written from your own disc, so it needs
    nothing else in the build.
  - Selector Costume Names does nothing: it needs TMST's Skin Selector package
    (tmst.ui.skin-selector) installed and switched on. Without that package the
    switch stays inert; restart the game after toggling.
  - The add-on is left out of a build when the Expanded's setup cannot set it up
    or build it: the game still runs, the game files the setup changed are put
    back from workspace\game-backup, and .setup\setup.log in the Expanded folder
    says why. Attach that log to a report.
  - Jarkins missing from the Mods page: the build did not include the add-on,
    and .setup\setup.log says why. An Expanded older than the add-on - one
    without the 1.7.0 skin and outfit API the packs are built on - is refused
    there in one sentence: update Tekken 3 Expanded, set it up once, then
    Update & play here again. "Add-ons skipped" in the Expanded's setup leaves
    the add-on out too: clear it, then Update & play.

WHAT IS IN THE FOLDER
---------------------
  README.txt            this file.
  Setup Jarkins.cmd     the file you open after dragging the folder in.
  setup\                the installer window it opens (jarkins_install.py):
                        Install & play builds the game with the add-on in.
  addon.cmake           read by the Expanded's build: links the C sources into
                        the game and stages the packages beside it.
  skin-previews.html    every pack's L1 gallery card with its costume name on
                        one page (this download's approved packs); open it in a
                        web browser. The build refreshes it.
  cmake\                the gallery catalogue step addon.cmake runs.
  src\                  the C sources (overlay, input display, damage, HUD
                        colours, the fun toggles, skin packs, selector costume
                        names).
  core-src\             the game's own 1.7.0 src\ the hooks are written into,
                        with shape.txt: the two src\ generations setup may write
                        it over (the base, and this release's).
  data\                 the bindings the add-on reads: guest-cards.txt (which
                        guest pack a card installs), guest-keys.txt (which key
                        picks which costume), guest-defaults.txt (which pack
                        the launch shows) and selector-names.txt (the names for
                        the T3, TTT and LEGACY rows of TMST's Skin Selector).
  tools\                pack_patches.py and the packs' patches: the packs' files
                        are written back from your own disc before the build
                        stages them. skin_previews.py builds skin-previews.html
                        on every build.
  mods\                 the package manifests the launcher's Mods page lists
                        (jarkins.lab, jarkins.selector-names, one per skin pack
                        under jarkins.skin.mods and one per guest costume under
                        jarkins.guest.*) and the gallery cards in
                        jarkins-gallery.
  workspace\            the installer's log, and game-backup\: the copies it
                        keeps of each game file before it changes it.

Tekken 3 and all its characters are trademarks of Bandai Namco Entertainment
Inc. This is a fan-made, non-commercial add-on, not affiliated with or endorsed
by them. No disc image, BIOS or ROM is included.
