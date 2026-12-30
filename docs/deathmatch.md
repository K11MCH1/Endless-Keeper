# Deathmatch

Open **Multiplayer → Deathmatch** to host a lobby. To join, go to **Multiplayer → World List** and choose a row marked **Deathmatch** in the Type column. Other worlds are marked **Endless**. Use the same build and game data on each device. The lobby uses UDP 5568 and the game normally uses UDP 5556, with fallbacks through 5559. The lobby can still be used offline against AI if the lobby port is busy.

The host occupies the first slot. Tap **Edit Slots** to pick **Open**, **AI** or **Empty**, then select the desired total. This keeps the humans in their seats. To adjust one slot, open the dropdown beside its name.

| Slot | Effect |
| --- | --- |
| Open | The next human can join an available slot in a network lobby. |
| AI | A computer player occupies the slot and is automatically ready. |
| Empty | Nobody occupies this slot and new players cannot take it. |

Changing a human's slot removes that player. A match can include **16 players total**, including the host. All 16 can be human, or the host can fill up to 15 slots with AI. Choose **Edit Slots → AI → 15** for a full solo match. Custom maps expose one slot per Heart, including the host. Switching to a smaller map keeps current participants if they all fit.

## Teams and starting points

New participants start on separate teams. Choose the same team number to play together. The board groups teammates between gold lines. Each human selects their own colour, faction and team. The host also controls AI selections. The eight colours are red, blue, green, yellow, orange, purple, white and black. Repeated colours use different shades. For 8v8, assign eight players to Team 1 and eight to Team 2.

The Query panel uses the lobby colour and shade for each keeper's room and face icons, including repeated colours.

Press F9 to toggle full map visibility when playing alone against AI. If another human started the match, F9 stays locked even after they disconnect. All other cheats remain disabled regardless of host preferences or server roles. Show Resources and Portals still controls those tiles for all players.

The preview uses the Full Map terrain colours and shows the opening layout before fog and moving units. Neutral portals stay on one colour of their usual cycle. Turning off **Show Resources and Portals** hides those features in the preview too. Changing a start or adding a keeper redraws the projected bases without reserving any unclaimed rings.

Click a ring on the preview to claim that Dungeon Heart. The number inside the ring indicates claim order. Click it again to release it. After claiming their own Heart, the host can tap free rings to assign AI starts in displayed list order. A host can also release an AI claim by clicking its ring. Unclaimed starts are assigned at launch, favouring positions far from other occupied Hearts.

**Game Rules** opens the Deathmatch rules. Everyone can inspect them. Only the host can apply changes. The host also chooses the map and the AI style. Changing the map releases start claims. Roster, rules and selection changes clear human readiness.

Click or tap outside a dropdown to dismiss it. **Cancel** at the bottom of Game Rules discards the draft. **Apply** updates the match and saves the host's choices locally.

The host's next lobby restores the applied rules, map, generated seed, size and biome, AI style, open and empty slots, and the host and AI teams, colours and factions. If a saved custom map is unavailable or no longer fits the roster, the lobby chooses a compatible board. Guests return to open slots. Spawn claims, chat, readiness and reconnect tickets belong to the individual match. Joining another host leaves local preferences alone.

The first tab, **General**, sets starting gold and imps. **Friendly Fire** starts off, protecting allies from damage. **Allow Computer Assist** starts on. Turning it off prevents human players from using the assistant and leaves AI opponents in play.

**Ruleset** has two choices.

* **Endless** preserves Deathmatch's accelerated economy, mining XP, room and trap upgrades, interactive room and Heart panels, creature window and optional day, season and quake events.
* **Classic** uses finite gold, ordinary training and creature level curves up to level 10, automatic research without gold fees, and Workshop crates. It disables mining XP, automatic imp healing at the Heart, the room and Heart menus and their floating icons, the Rap Sheet, and the Endless events. Switching back restores the host's event choices.

Both rulesets use the selected roster, factions, teams, technology restrictions, starting resources, bounded arena and Heart victory conditions. Deathmatch never starts Endless campaigns, Circles, progression books, raids or bosses.

**Library research** has five tiers. Complete any three technologies in a tier to open the next. If the host leaves fewer than three to research, complete those remaining. Empty tiers are skipped. The Library shows locked items dimmed and explains the first unmet requirement. Select an available item to prioritize it after the paid task finishes. Classic keeps its automatic queue.

All Libraries belonging to one keeper share diminishing returns. At 20 turns per second and eight effective research points per turn, the five tiers take approximately 23, 40, 60, 85 and 115 seconds per technology. These estimates exclude time waiting for gold and depend on staffing and efficiency.

**Show Resources and Portals** starts on and works with either ruleset. Every keeper sees neutral portal rooms, gold, dense gold and gems from the start using the normal map and minimap colours. Turn this off to discover them through exploration instead.

The Creatures tab includes the functional Keeper and Undead recruits, Ghost and the Horned Reaper. Vampire is shared across both factions. Create Tunneller, Slow, Flight, Freeze, Midas Door, Secret Door, Ballista Trap, Sentry Trap and TNT start switched off. The host can enable them.

Use **General** to address the whole lobby or **Team** to address current teammates. Press Enter to focus chat, then Enter again to send. Page Up and Page Down scroll the selected channel. Use the mouse wheel, swipe or drag the scrollbar to scroll chat history, rules and long dropdowns. Hold the chat input for selection and clipboard actions. The conversation expands above the keyboard.

Choose **Ready** when finished. The button shows how many players are ready. **Unready** withdraws your confirmation. The host can start with at least two opposing teams once every human is ready. All players wait on the loading screen until each human has received their own dungeon. AI loading follows the host. The last surviving team wins.

## Returning to a match

After a disconnection the World List shows how many players are away. Reopen the same row on the same device and game profile. A saved seat is tied to the match, so changing the display name does not release it. A new player will see **Game is full**. The last eight seat reservations are kept under the save directory.

The host sends one other player a checkpoint before play and refreshes it roughly every five seconds. If the host disconnects, that player takes over at the last complete checkpoint. Other clients look for the same match on the World List and rejoin automatically. The old host can rejoin from the list. A timeout can briefly interrupt play and recent actions may roll back. This requires the standby to stay online and be reachable as a host. There is no migration before the initial checkpoint or if both hosts disappear together.

## Maps

Gold and dense gold run out at normal mining rates under both rulesets. Gems yield gold indefinitely. Custom maps supply their own deposits. Keep resources outside the rock rim, Heart and starting portal footprints.

On procedural boards the host selects **Resources** before starting. **Gold** gives each start a finite deposit and scatters finite veins across the map. **Gems** gives each start a permanent mine without gold veins. **Mixed** (default) adds four contested gem tiles near the centre to the finite layout. Seed mode retains the selected resource setting.

**Custom** is the default. A new lobby prefers **The Crucible** when installed, otherwise the first compatible custom map. Returning hosts resume their saved selection.

**Select map** opens on **Deathmatch** for `.dmap` arenas and detailed `.slb` maps in `multiplayer/deathmatch/`. **Classic** lists other compatible KeeperFX `.slb` maps by their `.lof` title when available. Both lists show the playable grid size after import and the number of starting positions. Maps with fewer starts than current participants are disabled. Remove participants to enable smaller maps. Selecting a map refreshes the preview and resets starting claims. The map category is independent of the match ruleset. If there are no usable maps, the host can still play on a procedural board.

Every arena has fixed boundaries. A solid, irregular rock rim seals all four sides. Deathmatch has no Circles of Hell progression or circle lines. Undiscovered enemy Hearts have no location markers.

Choose **Procedural** to adjust the **Map size** slider and **Biome**. The slider starts at **170 slabs** and moves in single slabs from 152 to 208. The host generates the entire board on release. Each size offers 16 starting points in opposite pairs, with adjacent Hearts at least 32 slabs apart. Use **New seed** to roll a new map. Diggable approaches link the perimeter and cross the centre.

To reuse a seed, first choose the map size and biome in **Procedural**. Switch **Map Type** to **Seed** to lock those settings. Enter a number from 1 to 99999999 and select **Generate** or press Enter. Everyone sees the new map with its seed underneath. Switching directly from **Custom** to **Seed** uses 170 slabs and a random biome.

For a custom arena, place a file in the game's `multiplayer` directory or one directory below it. Choose **Custom → Select map**. Only the host needs the file. The lobby sends a compressed, full-resolution copy of the terrain. Joining players verify it against the host's map checksum and reuse it at launch. When only the older reduced preview arrives, the loading screen still downloads and verifies any missing arena. The cache contains terrain and Heart positions and holds up to sixteen arenas.

* A `.dmap` file is a square text grid, 4 to 13 characters per side. Each character represents a 16 × 16 slab chunk. Include between 2 and 16 Hearts. The examples include four starts on [The Crossing](../multiplayer/deathmatch/The%20Crossing.dmap) and 16 on [The Crucible](../multiplayer/deathmatch/The%20Crucible.dmap).
* An unpacked KeeperFX `.slb` can supply a square terrain grid from 32 to 208 slabs per side. Store each slab as a little-endian 16-bit value. Deathmatch centres the map on a chunk grid and snaps the 3 × 3 Heart rooms to chunk centres. Two starts cannot share a chunk. Terrain includes rock, gold, dense gold, gems, path, earth, water, lava and portal slabs. Deathmatch supplies the dungeons, workers and economy. Custom scripts, units and room layouts are not imported.

### Optional map details

Place a UTF-8 `.lof` file beside a `.slb` or `.dmap` with the same base name. See [The Forgotten Temple.lof](../multiplayer/deathmatch/The%20Forgotten%20Temple.lof). The lobby reads `NAME_TEXT`, `AUTHOR`, `VERSION`, `CREATED` and `UPDATED`. Dates use YYYY-MM-DD. Add a one-line UTF-8 summary in `DESCRIPTION` and an optional Spanish translation in `DESCRIPTION_ES` (up to 383 bytes each). The card wraps the summary and falls back to the available language. A legacy `DATE` appears when neither specific date is available. The information button beside the title opens a card with only the supplied fields. Click outside to dismiss it. The host shares these details with guests automatically.

### Optional map restrictions

In a custom map's `.lof` file, use `DM_DISABLE = SEASONS, DAY_NIGHT` to turn off specific options. Supported names are `SEASONS`, `DAY_NIGHT`, `QUAKES`, `SHOW_RESOURCES`, `FRIENDLY_FIRE` and `COMPUTER_ASSIST`. Omit the line for normal lobby behaviour. A map can only disable options. The lobby shows a reason on each locked row and retains the host's preferences for the next map.

### The Forgotten Temple

[The Forgotten Temple](../multiplayer/deathmatch/The%20Forgotten%20Temple.slb) is a 208 × 208 arena with four rotationally symmetric starts. Each approach to the central temple has a fortified neutral portal, two archers, two barbarians and two gold chests. An abandoned ruin near each outer corner shelters one recruitable level 1 dwarf. Each outer sector hides a walled human outpost with two wooden doors, a training room, an archer, a barbarian and two chests. Seasons are disabled to keep portal conditions stable. Each quadrant has 180 finite gold slabs across seven seams, including three outer deposits of 24, 20 and 20. Narrow lava rivers wind from the outer rim into the citadel. Each splits briefly around an island. Four claimable neutral bridges, each two slabs wide, connect neighbouring quadrants outside the braced gates. Four libraries and four training rooms surround the inner shrine. The central sanctuary holds four more chests and permanent mines guarded by four knights, four wizards and a level seven champion. Guards patrol clear paths up to three slabs from their posts and return between rounds. They receive no reinforcements. Defeating them is optional. Heart and team victory rules still apply.

For detailed `.slb` arenas in `multiplayer/deathmatch/`, a 3 × 3 portal centred six slabs north, east, south or west of a Heart sets the home portal position. The following individual slabs in that folder act as placement markers on walkable ground. Use at most 256 markers per map and 48 per aligned 16 x 16 chunk and keep them outside starting footprints. Players need a build that understands these markers.

| Slab | Spawn |
| --- | --- |
| Guard post (53) | Archer, level 2 |
| Barracks (40) | Barbarian, level 3 |
| Library (18) | Wizard, level 4 |
| Training (24) | Knight, level 4 |
| Temple (32) | Knight, level 7 |
| Treasury (16) | Unowned gold chest |
| Torch dirt (3) | Lit torch |
| Temple wall (33) | Temple statue |
| Draped wall (4) | Stone pillar |
| Entrance wall (15) | Lantern post |
| Prison wall (21) | White guard flag |
| Workshop wall (29) | Barrel |
| Graveyard wall (35) | Guardian statue |
| Lair wall (39) | Candlestick |
| Barracks wall (41) | Banner |
| Prison (20) | Neutral level 1 dwarf, recruitable on sight if capacity allows |

Bridge (51) creates a neutral bridge over lava in authored Deathmatch packs. Claimed ground (11) and the six decorations from lantern post through banner use hero-owned floor for courtyards and patrol routes. In this folder, torch wall (5), wooden door (42 or 43), braced door (44 or 45), library wall (19) and training wall (25) create hero-owned reinforced walls, wooden doors, braced doors, libraries and training rooms. These structural tiles do not count towards the marker limit.

### Compact map symbols

| Character | Terrain |
| --- | --- |
| `H` | Starting point |
| `.` | Earth |
| `p` | Path |
| `#` | Rock |
| `g` or `G` | Gold or dense gold |
| `*` | Gems |
| `L` | Lava |
| `~` | Water |
| `i` | Ice |

## Implementation map

* `front_main.c`, `front_deathmatch.inc`, `front_dm_board.inc` and `front_dm_options.inc` handle navigation, input, layout and the rules draft.
* `dm_lobby.c` owns roster revisions, chat delivery, per-player reservations and the loading barrier. The slot is the host's stable row identifier. A seat is an index in the compact roster. Only the frozen roster maps seats to engine player numbers.
* `dm_maps.c`, `world_dm_arena.inc` and `world_gen.c` share the preview terrain and start positions. `world_stream.c` binds Hearts and establishes ownership and alliances.
* `world_loading.c`, `net_lobby.c`, `net_spectator.c` and `net_state.c` handle the transition into the running world. The server keeps exchanging packets at turn two until all seated clients have applied their first world state.
* `world_net.c` and `world_menu.c` handle discovery, session type, the away count and reconnects. `net_resync.cpp` and `net_game.c` pack and restore simulation checkpoints. The promoted server rebuilds navigation from terrain.
* See [Deathmatch test settings](test-settings.md) for the menu and rule checks.
