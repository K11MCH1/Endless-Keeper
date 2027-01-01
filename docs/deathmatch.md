# Deathmatch

Open **Multiplayer → Deathmatch** to host a lobby. To join, go to **Multiplayer → World List** and choose a row marked **Deathmatch** in the Type column. Other worlds are marked **Endless**. **Refresh** checks the hub, local network and saved addresses again. Use the same build and game data on each device. The lobby uses UDP 5568 and the game normally uses UDP 5556, with fallbacks through 5559. Hosts request automatic router forwarding for both ports and keep the lobby open for reconnects during play. The lobby can still be used offline against AI if the lobby port is busy.

The host occupies the first slot. Tap **Edit Slots** to pick **Open**, **AI** or **Empty**, then select the desired total. This keeps the humans in their seats. To adjust one slot, open the dropdown beside its name.

| Slot | Effect |
| --- | --- |
| Open | The next human can join an available slot in a network lobby. |
| AI | A computer player occupies the slot and is automatically ready. |
| Empty | Nobody occupies this slot and new players cannot take it. |

Changing a human's slot removes that player. A match can include **16 players total**, including the host. All 16 can be human, or the host can fill up to 15 slots with AI. Choose **Edit Slots → AI → 15** for a full solo match. Custom maps need a Heart for each participant.

## Teams and starting points

New participants start on separate teams. Choose the same team number to play together. The board groups teammates between gold lines. Each human selects their own colour, faction and team. The host also controls AI selections. The eight colours are red, blue, green, yellow, orange, purple, white and black. Repeated colours use different shades. For 8v8, assign eight players to Team 1 and eight to Team 2.

The Query panel uses the lobby colour and shade for each keeper's room and face icons, including repeated colours.

Cheats are disabled in all Deathmatches, including private games against AI. Neither a host preference nor a server role can enable them. F9 cannot reveal the map. Show Resources and Portals still controls those tiles for all players.

The preview uses the Full Map terrain colours and shows the opening layout before fog and moving units. Neutral portals stay on one colour of their usual cycle. Turning off **Show Resources and Portals** hides those features in both the lobby preview and the Custom map thumbnails. Changing a start or adding a keeper redraws the projected bases without reserving any unclaimed rings.

Click a ring on the preview to claim that Dungeon Heart. The number inside the ring indicates claim order. Click it again to release it. After claiming their own Heart, the host can tap free rings to assign AI starts in displayed list order. A host can also release an AI claim by clicking its ring. Unclaimed starts are assigned at launch, favouring positions far from other occupied Hearts.

**Game Rules** opens the Deathmatch rules. Everyone can inspect them. Only the host can apply changes. The host also chooses the map and the AI style. Changing the map releases start claims. Roster, rules and selection changes clear human readiness.

Click or tap outside a dropdown to dismiss it. **Cancel** at the bottom of Game Rules discards the draft. **Apply** updates the match and saves the host's choices locally.

A new lobby created by the host restores the applied rules, map, generated seed, size and biome, AI style, open and empty slots, and the host and AI teams, colours and factions. If a saved custom map is unavailable or no longer fits the roster, the lobby chooses a compatible board. Guests return to open slots. Spawn claims, chat, readiness and reconnect tickets belong to the individual match. Joining another host leaves local preferences alone.

The first tab, **General**, sets starting gold and imps. Choose 2,000, 4,000, 10,000, 25,000 or 50,000 gold. A saved zero start resets to 4,000. **Friendly Fire** starts off, protecting allies from damage. **Allow Computer Assist** starts on. Turning it off prevents human players from using the assistant and leaves AI opponents in play.

**Ruleset** determines how keepers start and progress.

| Rule | Classic | Endless |
| --- | --- | --- |
| AI starting gold and imps | Same as humans | Twice the selected amounts |
| Creature limit per keeper | 200 | 30 |
| Heart regeneration | KeeperFX settings, 4 health every 8 turns by default | Accelerated after a damage cooldown |
| AI targeting | Must discover an enemy Heart first | Can locate Hearts through fog |
| Human training XP | 1× | 10× |
| Library | KeeperFX research order and point costs, no gold fees | Custom research projects and gold fees |
| Enabled doors and traps | Manufactured as Workshop crates | Library research unless unlocked at the start |

Extra portals do not raise either creature limit. Classic Libraries use the research list in `rules.cfg`, skip disabled or already unlocked items and carry surplus points forward.

Classic creatures follow KeeperFX level curves up to level 10. Classic disables mining XP, automatic imp healing at the Heart, room and trap upgrades, room and Heart menus and their floating icons, the creature window, the Rap Sheet and Endless events. Switching back restores the host's event choices.

Both rulesets use KeeperFX mining yields and loose gold values. Gold and dense gold run out. Gems remain renewable.

Both rulesets use the selected roster, factions, teams, technology restrictions, starting resources, bounded arena and Heart victory conditions. Deathmatch never starts Endless campaigns, Circles, progression books, raids or bosses.

**Show Resources and Portals** starts on and works with either ruleset. Every keeper sees neutral portal rooms, gold, dense gold and gems from the start using the normal map and minimap colours. Turn this off to discover them through exploration instead.

The Creatures tab includes the functional Keeper and Undead recruits, Ghost and the Horned Reaper. Vampire is shared across both factions. Create Tunneller, Slow, Flight, Freeze, Midas Door, Secret Door, Ballista Trap, Sentry Trap and TNT start switched off. The host can enable them.

Use **General** to address the whole lobby or **Team** to address current teammates. Press Enter to focus chat, then Enter again to send. Page Up and Page Down scroll the selected channel. Use the mouse wheel, swipe or drag the scrollbar to scroll chat history, rules and long dropdowns. Hold the chat input for selection and clipboard actions. The conversation expands above the keyboard.

Choose **Ready** when finished. The button shows how many players are ready. **Unready** withdraws your confirmation. The host can start with at least two opposing teams once every human is ready. All players wait on the loading screen until each human has received their own dungeon. AI loading follows the host. The last surviving team wins.

## Match Report

When the Information message appears, press **Space** or tap **Finish** on Android. Defeat freezes your view immediately and plays the defeat announcement. Leaving through the game menu forfeits your seat and opens the report. A disconnected keeper who is still in play can reconnect.

**Gold**, **Creatures** and **Rooms** show each keeper's balance, army size and number of rooms. Each chart takes five seconds to draw. After three seconds the next tab opens, ending on **Stats**. Choose a tab to take over navigation.

Hover over a name to bring its line to the front and highlight its events, including team results. Click or tap a name to keep it highlighted. Click another name to switch, or click outside the chart to clear. The event list shows the times of victories, defeats and disconnections. Scroll for more events or to compare additional columns in **Stats**.

Attracted creatures come from portals. Conversions include prison and torture outcomes. Temple rewards have their own count. Favorite creature is the most frequently joined army creature. A room counts once regardless of its area. Gold gathered counts mining and excludes starting gold.

**Continue** returns everyone to the same lobby with their teams, colours, factions, manual Heart choices, map and rules intact. Human players ready up again. If you leave play early, your report ends there. The lobby stays read-only until the match ends for the remaining players.

## Player Profile

Click the top-left portrait on the main menu, Singleplayer, Multiplayer, My Stats or World List to open **Player Profile**. Closing the profile returns you to the previous screen. You can also open the same profile from the Deathmatch lobby or the Social screen in a world. The left column shows your portrait, name, player ID and profile creation date. The empty medallion reserves space for a future rank.

Click the portrait with the pencil to choose from 30 creatures or **Upload image**. The file picker requests your Documents folder and falls back to the game folder. Some devices choose their own starting location. JPG, JPEG, PNG and GIF files are supported. Animated GIFs play in the menu, profile, editor and multiplayer portraits.

Drag to position the image in the circle. Zoom with the slider, buttons or mouse wheel. **Rotate** turns it a quarter turn clockwise and **Mirror** flips it horizontally. **Reset** restores the original framing. **Apply** saves the picture and **Cancel** discards the preview. Use **Edit current** to adjust the saved portrait later.

Images can be up to 16 MiB, 8192 pixels per side and 16,777,216 pixels total. GIFs can have up to 512 frames with a combined limit of 33,554,432 pixels counting the full canvas for each frame.

In the Deathmatch lobby, match report and Endless Social list, click a human player's portrait to see their profile. You can view their statistics and achievements for both modes. Only your own profile has an editor, filters and history. AI slots, offline keepers and players without a shared profile have no clickable portrait.

In ordinary lobbies and worlds on compatible versions, the game shares a circular thumbnail, player ID, profile creation date and summary statistics with other players in the session. Long GIFs use up to 24 frames spread over the whole loop. These statistics come from each player's device and are unverified.

**Overview** compares the two modes. Each mode has its own **Stats** and **History**. Choose a history row to see that dungeon's progress or the match scoreboard. **Achievements** shows four milestones for each mode.

Deathmatch filters apply to both the statistics and the history. PvP means at least one human opponent. A game with a human teammate against bots counts as AI. You can also filter by teams or free for all, and by Classic or Endless rules. Only completed matches count towards win rate, streaks, duration and combat totals. The final host report decides team results even when you lost your Heart earlier. When the last human falls with multiple teams still in play, surviving teams draw and eliminated teams keep their losses. A match without that report stays **Unresolved**. The profile tracks forfeits and disconnects reported for your seat separately.

In Endless, resuming a world updates your existing record. Loading an older save keeps the highest counters already recorded for that dungeon. Creating another world with the same seed starts a fresh record.

The profile belongs to the active save folder. Changing your nickname keeps your history. Back up `player-profile.dat` and `player-portrait.dat` with your saves. The portrait file keeps the crop settings and a local copy of any imported image, including its metadata. The original image, file path, metadata and individual history entries stay on your device. Deleting a world leaves its record in the profile. The game keeps this history on your device. World friendships and alliances still belong to the world where you made them.

## Online accounts

On the first visit to a new save folder, choose **Register** to create an Online profile or **Skip** to play locally. You can register later by either route.

* Click the portrait at the top left of the main menu, then **Online → Register** on the profile overview.
* Choose **Multiplayer → My Stats → Register**.

Pick a public username and a password. Names are unique regardless of case. Use 3–19 characters, starting with an English letter or digit. The rest can also include spaces, dots, underscores and hyphens. End with a character other than a space. Use at least eight characters for the password. Type it again in **Confirm password**. If the entries differ, check the first password and retype the confirmation. No email address, real name or other contact details are requested. Keep the password safe.

After registration, the game shows a **one-use recovery code** with 13 characters in groups of four, five and four. Click the code to highlight it, then press **Ctrl+C**. You can also right-click the code and choose **Copy**, or use the **Copy** button. Paste it somewhere private. When entering it in the game, capitalization, spaces and hyphens are optional.

Choose **Save recovery file** to save your username and code together in a plain text file, or write them down. Keep the code private. Anyone with it can reset your password. **If you lose both your password and this code, you cannot recover your account.**

* Already registered or lost your code? Open **Online → Account → Recovery code**. Enter your current password and choose **Create new code**. Your old code stops working.
* Forgot your username or password? Select **Forgot username or password?** on the login screen. Enter your code to see your username. If that is all you need, choose **Back**. The code still works.
* To set a new password, enter it twice and choose **Reset password**. This signs you out on every device and replaces the old code. Save the new code under a new filename. Choose **Done** and log in with your new password. You keep your profile and progress.

**Remember login** starts unchecked. Check it on a private device for up to 30 days of access. Otherwise closing the game clears the local login. **Account** lets you log out, sign out other devices or share your cropped portrait. Choosing **Use my local portrait** shares the thumbnail, including animation. **Reset portrait** restores the Online creature portrait. Your original image stays on the device.

**Online → Play** lists compatible Endless worlds and offers **Ranked** or **Casual** when a dedicated Deathmatch server is available. Online Deathmatch pairs two people. After a connection loss, log in with the same account and use **Play → Rejoin**. The server allows one minute to return after detecting the disconnect. A missed return against a connected opponent counts as a loss. If both are gone at timeout the game is void.

The Online profile has separate **Endless** and **Deathmatch** histories. Click the season to switch to **All time**. Arrows select earlier quarters. The leaderboard shows ranked Deathmatch ratings after five placements, plus boards for highest day, keepers defeated, heroes killed and account XP. The **Global** button filters to you and your friends. Click a name to inspect a public profile.

Only games verified by the Online service earn account XP, levels, titles, frames or leaderboard positions. **Rewards** shows the requirements and lets you cycle through unlocked cosmetics. Local statistics, saves and previous games never grant Online progression. Existing World List games and ordinary Deathmatch lobbies continue to work independently. See the [Online service guide](../online/README.md) for the scoring rules and hosting instructions.

## Social panel

Click the people icon on the right edge of the main menu, Singleplayer, Multiplayer, World List or a Deathmatch lobby. Sign in to use Social. A green dot means a player is online in the menus. To share your chosen portrait or animation with friends, select **My Stats → Account → Use my local portrait**.

* In **Social**, click **Add Friend** and enter part of a username or an exact eight-character Online ID. The magnifying glass filters your own list. Online friends are separate from allies in a world.
* In **Chat**, choose **New Chat**, select a friend and press **Chat**. You can also right-click a friend to message them or view their profile. The service keeps the latest 50 messages per conversation. Unfriending or blocking clears the conversation for both players.
* In a networked Deathmatch lobby, right-click an available friend and choose **Invite to Lobby**. Turn **Accept Invites** off to stop receiving lobby invitations. An accepted invite opens the matching lobby through World List discovery. Invites expire after two minutes.
* Click **Accept** or **Refuse** on a notification. After ten seconds the popup disappears. The number on the tab counts pending requests and invitations, which you can still answer in **Social**.
* Right-click a friend and choose **More → Block**. This removes the friendship and prevents direct messages and invitations. World List hides games advertised with the blocked account's Online ID. Older or anonymous hosts may have no ID. Open **… → Block List** and right-click a player to unblock them. Reconnecting requires a new friend request.

## Returning to a match

After a disconnection the World List shows how many players are away. Reopen the same row on the same device and game profile. A saved seat is tied to the match, so changing the display name does not release it. A new player will see **Game is full**. The last eight seat reservations are kept under the save directory.

The host sends one other player a checkpoint before play and refreshes it roughly every five seconds. If the host disconnects, that player takes over at the last complete checkpoint. Other clients look for the same match on the World List and rejoin automatically. The old host can rejoin from the list. A timeout can briefly interrupt play and recent actions may roll back. This requires the standby to stay online and be reachable as a host. There is no migration before the initial checkpoint or if both hosts disappear together.

## Maps

**Custom** is the default. The lobby opens on **The Crucible** when installed, otherwise the first compatible custom map. If there are no usable maps, the host can still play on a procedural board.

Every arena has fixed boundaries. A solid, irregular rock rim seals all four sides. Deathmatch has no Circles of Hell progression or circle lines. Undiscovered enemy Hearts have no location markers.

Choose **Procedural** to adjust the **Map size** slider and **Biome**. The slider starts at **170 slabs** and moves in single slabs from 152 to 208. The host generates the entire board on release. Each size offers 16 starting points in opposite pairs, with adjacent Hearts at least 32 slabs apart. Use **New seed** to roll a new map. Diggable approaches link the perimeter and cross the centre.

To reuse a seed, first choose the map size and biome in **Procedural**. Switch **Map Type** to **Seed** to lock those settings. Enter up to eight digits from 1 to 99999999 and select **Generate** or press Enter. Everyone sees the new map with its seed underneath. Switching directly from **Custom** to **Seed** uses 170 slabs and a random biome.

### Custom map browser

The host opens **Custom → Select map**. Each thumbnail uses the playable terrain, including resources, portals and every possible Heart. Gold is yellow, gems are turquoise, portals are magenta, water is blue and lava is orange. A matching KeeperFX `.own` file supplies each Heart's original dungeon colour. Otherwise the thumbnail uses start order. These colours travel with downloaded maps and leave the lobby's player choices unchanged. The player count comes from the actual starting points. Hover to highlight a map. Choose a map with enough starts for the current players and AI to return to the lobby and update everyone's preview. **Back** leaves the selection unchanged.

| Tab | Where the game looks |
| --- | --- |
| Classic Maps | `multiplayer/classic` and `multiplayer/original` |
| Community Maps | `multiplayer/community`, loose files under `multiplayer` and other packs one folder deep |
| Developer's Maps | `multiplayer/developer`, plus the two bundled maps in older `multiplayer/deathmatch` installations |
| Favorites | Starred maps from the three sources, saved locally in `deathmatch-favorites.bin` |

Click or tap the star in the upper right of a card to add or remove a favorite. A filled yellow star marks a favorite when the pointer moves away. The **View** slider has eight stops, left to right, for **Extra large icons**, **Large icons**, **Medium icons**, **Small icons**, **List**, **Details**, **Tiles** and **Content**. It starts at Large icons. **Sort** orders by player count, name, author or creation date. Choose the same field again to reverse the order. Scroll with the wheel, a swipe or the scrollbar.

Only the host needs the original map. The lobby sends full-resolution terrain and the map information. If a guest has only the older reduced preview, loading retrieves any missing terrain. At launch the guest saves a verified copy of a missing custom map in its source directory as `arena-<checksum>.dmboard`. Developer maps stay in `multiplayer/developer`. Hosts without a source tag default to Community Maps. The downloaded board contains terrain, starts and plain display metadata. It can be hosted again and survives eviction from the temporary match cache.

### Map files

Put a UTF-8 `.lof` file next to an arena with the same base name to supply **Details**. Dates sort best in YYYY-MM-DD format. The game looks for `DESCRIPTION_` followed by its three-letter language code and falls back to `DESCRIPTION`. Missing fields show a dash or a localized absence message. The original author's name travels with the map.

```ini
NAME_TEXT = Crystal Lake
AUTHOR = Map Maker
VERSION = 1.2
DATE = 2026-01-01
UPDATED = 2026-01-03
DESCRIPTION = Four dungeons face each other across a lake.
DESCRIPTION_SPA = Cuatro mazmorras se enfrentan a orillas de un lago.
```

* A `.dmap` file is a square text grid, 4 to 13 characters per side. Each character represents a 16 × 16 slab chunk. Include between 2 and 16 Hearts. The examples include four starts on [The Crossing](../multiplayer/developer/The%20Crossing.dmap) and 16 on [The Crucible](../multiplayer/developer/The%20Crucible.dmap).
* An unpacked KeeperFX `.slb` can supply a square terrain grid from 32 to 208 slabs per side. Store each slab as a little-endian 16-bit value. Deathmatch centres the map on a chunk grid and snaps the 3 × 3 Heart rooms to chunk centres. Two starts cannot share a chunk. Terrain includes rock, gold, dense gold, gems, path, earth, water, lava and portal slabs. Deathmatch supplies the dungeons, workers and economy. Custom scripts, units and room layouts are not imported.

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

* `front_main.c`, `front_deathmatch.inc`, `front_dm_board.inc`, `front_dm_maps.inc` and `front_dm_options.inc` handle navigation, input, layout and the rules draft.
* `dm_lobby.c` owns roster revisions, chat delivery, per-player reservations and the loading barrier. The slot is the host's stable row identifier. A seat is an index in the compact roster. Only the frozen roster maps seats to engine player numbers.
* `dm_report.c` records the host's samples, totals and events. The v7 lobby protocol carries the report and standby history. `world_dm_report.inc` handles the local finish prompt, charts and table.
* `dm_maps.c`, `world_dm_arena.inc` and `world_gen.c` share the preview terrain and start positions. `world_stream.c` binds Hearts and establishes ownership and alliances.
* `world_loading.c`, `net_lobby.c`, `net_spectator.c` and `net_state.c` handle the transition into the running world. The server keeps exchanging packets at turn two until all seated clients have applied their first world state.
* `world_net.c` and `world_menu.c` handle discovery, session type, the away count and reconnects. `net_resync.cpp` and `net_game.c` pack and restore simulation checkpoints. The promoted server rebuilds navigation from terrain.
* `player_profile.c` and `player_profile.h` persist versioned local records. `game_loop.c` samples progress and captures final reports. Endless uses a world ID (the optional `WID1` save section in `world_stream.c`) and keeper slot. Deathmatch uses the lobby session, launch revision and seat.
* `player_profile_screen.inc` in `world_game_menu.c` handles both styles, filters, totals and milestones. `frontend.cpp`, `front_main.c`, `front_dm_board.inc` and `world_social_screen.c` open the same screen.
* `player_portrait.c` loads the creature art, checks and decodes custom images, samples animation frames and saves the portrait. `player_portrait_screen.inc` draws the main-menu portrait, identity column, gallery and editor.
* `online_screen.inc` in `world_game_menu.c` presents the welcome, forms and signed-in tabs. `online_client.c` handles the HTTPS calls and validates response data. `online_session.c` stores a remembered login in the save folder.
* `online_host.c` handles the dedicated game’s local assignment, roster, progress and results. `net_lobby.c` admits assigned people. `net_spectator.c` seats them. `dm_lobby.c` synchronizes the two clients and sends the match report. The [coordinator and supervisor](../online/README.md) live in `online/`.
* `player_card.c` produces and validates bounded RGB555 thumbnails and totals. `dm_lobby.c` relays cards by slot over the lobby connection. `world_cards.c` handles the optional Endless exchange through `net_state.c` and `net_exchange_common.c`. Cards stay outside the replicated game state. `player_badges.inc` draws and tests the portrait positions used in the lobby, Social and `world_dm_report.inc`.
* See [Deathmatch test settings](test-settings.md) for the menu and rule checks.
