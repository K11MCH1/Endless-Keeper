# Deathmatch

Open **Multiplayer → Deathmatch** to host a lobby. To join, go to **Multiplayer → World List** and choose a row marked **Deathmatch** in the Type column. Other worlds are marked **Endless**. Use the same build and game data on each device. The lobby uses UDP 5568 and the game normally uses UDP 5556, with fallbacks through 5559. The lobby can still be used offline against AI if the lobby port is busy.

The host occupies the first slot. Tap the arrow by **Player name** to pick **Open**, **AI** or **Empty**, then select the desired total. This keeps the humans in their seats. To adjust one slot, open the dropdown beside its name.

| Slot | Effect |
| --- | --- |
| Open | The next human can join an available slot in a network lobby. |
| AI | A computer player occupies the slot and is automatically ready. |
| Empty | Nobody occupies this slot and new players cannot take it. |

Changing a human's slot removes that player. The board can hold 14 participants, including the host. A map can limit the number of participants to the number of starting points it supplies. Choose **Player name → AI → 13** for a full solo match on a 14-start map.

## Teams and starting points

New participants start on separate teams. Choose the same team number to play together. The board groups teammates between gold lines. Each human selects their own colour, faction and team. The host also controls AI selections. Repeated colours use different shades.

Click a ring on the preview to claim that Dungeon Heart. The number beside your name matches the ring and indicates claim order. Click it again to release it. After claiming their own Heart, the host can tap free rings to assign AI starts in displayed list order. A host can also release an AI claim by clicking its ring. Unclaimed starts are assigned at launch, favouring positions far from other occupied Hearts.

**Game Rules** opens the Deathmatch rules. Everyone can inspect them. Only the host can apply changes. The host also chooses the map and the AI style. Changing the map releases start claims. Roster, rules and selection changes clear human readiness.

The Creatures tab includes the functional Keeper and Undead recruits, Ghost and the Horned Reaper. Vampire is shared across both factions. Create Tunneller, Slow, Flight, Freeze, Midas Door, Secret Door, Ballista Trap, Sentry Trap and TNT start switched off. The host can enable them.

Use **General** to address the whole lobby or **Team** to address current teammates. Press Enter to focus chat, then Enter again to send. Page Up and Page Down scroll the selected channel. On touchscreens, swipe the chat history, the map picker or the rule pages. Hold the chat input for selection and clipboard actions. The conversation expands above the keyboard.

Choose **Ready** when finished. **Unready** withdraws your confirmation. The host can start with at least two opposing teams once every human is ready. All players wait on the loading screen until each human has received their own dungeon. AI loading follows the host. The last surviving team wins.

## Returning to a match

After a disconnection the World List shows how many players are away. Reopen the same row on the same device and game profile. A saved seat is tied to the match, so changing the display name does not release it. A new player will see **Game is full**. The last eight seat reservations are kept under the save directory.

The host sends one other player a checkpoint before play and refreshes it roughly every five seconds. If the host disconnects, that player takes over at the last complete checkpoint. Other clients look for the same match on the World List and rejoin automatically. The old host can rejoin from the list. A timeout can briefly interrupt play and recent actions may roll back. This requires the standby to stay online and be reachable as a host. There is no migration before the initial checkpoint or if both hosts disappear together.

## Maps

Procedural maps sample the Endless generator. Pick a side length of 96, 128 or 160 slabs, a biome and a seed. The board preserves diggable approaches along the perimeter and across the centre.

For a custom arena, place a file in the game's `multiplayer` directory or one directory below it. Choose **Custom → Select map**. Only the host needs the file. The lobby sends a small preview. During loading, each client downloads and verifies the actual arena when it is missing from its local cache. The cache contains terrain and Heart positions and holds up to sixteen arenas.

* A `.dmap` file is a square text grid, 4 to 10 characters per side. Each character represents a 16 × 16 slab chunk. Include between 2 and 14 Hearts. See [The Crossing](../multiplayer/deathmatch/The%20Crossing.dmap) and [The Crucible](../multiplayer/deathmatch/The%20Crucible.dmap).
* An unpacked KeeperFX `.slb` can supply a square terrain grid from 32 to 160 slabs per side. Store each slab as a little-endian 16-bit value. Deathmatch centres the map on a chunk grid and snaps the 3 × 3 Heart rooms to chunk centres. Two starts cannot share a chunk. Terrain includes rock, gold, gems, path, earth, water and lava. Deathmatch supplies the dungeons, workers and economy. Custom scripts, units and room layouts are not imported.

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
