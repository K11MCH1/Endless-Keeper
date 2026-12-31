# Deathmatch test settings

Use disposable game data and an isolated network for multiplayer checks.

| Setting | Behaviour |
| --- | --- |
| `KFX_WORLD_MENU` | Comma-separated frontend steps. `W` opens the World List and `V` refreshes it. `bN` clicks the enabled button with ID N. `v0` opens a loopback client with a test name. `v1` and `v2` send General and Team messages. `v3` logs membership, chat counts and start eligibility. `v5` holds the chat box, `v6` fills its history, `v7` swipes up two rows, `v8` enters 12345678 in the focused Seed box, `v9` scrolls down one wheel step, `v10` tries to enter 123456789 and should leave 12345678, `v11` drags the list thumb to the bottom, `v12` and `v13` drag the size slider to its minimum and maximum, `v14` and `v16` fill a solo lobby to 14 or 16 participants with bots and `v100` through `v355` tap a placed control with ID minus 100. |
| `KFX_RULETEST=profiles` | With `KFX_WORLD_SOCIALTEST=30p`, check that Social opens the profile, the player's shared summary has a portrait and the right record count, the local keeper has one record for the world and that record includes time, level and kills. |
| `KFX_WORLD_SOCIALTEST=30p` | Open Social 30 turns into the session, click Player Profile after 12 more turns and close both panels after the checks. |
| `KFX_DM_TEST_SETTINGS=1` | Let scripted hosts read and update `deathmatch-settings.bin` in the disposable save folder. Menu automation otherwise ignores host preferences. |
| `KFX_DM_OFFLINE=1` | Open a local lobby without creating a listening socket. |
| `KFX_CHATBOX_IME=50` | Simulate a keyboard covering half the screen while typing. |
| `KFX_DM_GUEST` | Overrides the default name Guest when using `v0`. |
| `KFX_LOADING_SHOT=1` | Captures loading screens as the slowest participant advances. |
| `KFX_DM_REPORT_TEST` | With `KFX_RULETEST=deathmatch`, end the first round at turn 110. Use `normal` for a host win, `touch` with `KFX_TOUCH_TEST=1` for a host defeat using the touch Finish button, or `leave` for a voluntary exit. In `early` mode with a second human on an opposing team, the host loses at 110 and the other player continues until turn 720. |
| `KFX_RULETEST=deathmatch` | The test checks AI starting gold and workers before play, then human starts on turn 3. On turn 25 it damages the host Heart by 200 and a local host opens Query. On turn 100, the host checks that F9 keeps fog on locally and that cheat permissions stay off for the server and all human seats even with cheats requested. It also checks Query colours against the lobby, roster roles, workers, Hearts, portals, all four rock edges, map and camera limits, disabled Circles, factions, alliances, portal and mineral fog for all seats, mining XP, finite gold seams, KeeperFX mining and pile values, Heart healing, AI Heart visibility before and after discovery, keeper limits, Library research and Workshop availability, training XP and level cap, ruleset, friendly damage and Computer Assist permissions against the lobby. |

Insert `b128,v234,v15,v3,v234,v120,v235,b129,v3,` before claiming a Heart. The outside tap (`v15`) over the visibility checkbox should dismiss the list and leave Endless and visibility on. The second report should show Classic and visibility off. Run again with the test settings switch enabled in both processes and check the first `v3` in a fresh lobby before changing any settings.

For the host map browser, use `KFX_DM_OFFLINE=1` with `KFX_WORLD_MENU=t250,s41,b157,b254,b138,v35,v18,v17,b139,v18` on a fresh profile with both developer maps. Check that Details shows the map information and that tapping a star keeps the browser open. Reopen Favorites after restarting, then use `v261,t500,v18` to select its first card. The report should show a closed browser and the selected map. A two-process check should also verify that a new map reappears in the guest's correct source tab after loading.

* `b254` opens Select map. `b136` through `b139` pick Classic, Community, Developer's and Favorites. `b125` goes back.
* `v30` through `v37` drag the view slider to each stop in order. `b122,b21` sorts by name. Repeat to reverse the direction.
* `v17` taps the first visible star. `v19` and `v20` hover the star and its card. `v18` reports the browser state, counts, scroll position and active board.

To check the map controls, insert `v3,v12,v3,v353,v120,v3,v12,v3,v13,v3,v353,v122,v12,v3,` before the first Heart tap. Verify that Custom keeps the map's own size, Procedural starts at 170 and reaches 152 and 208, and Seed stays at 208 until the host returns to Procedural. Generate a valid seed before starting.

For a seeded check, insert `v353,v122,v258,v10,v3,v8,v259,v3,b128,b155,b156,b137,v7,v9,v11,b129,v3,` immediately before the first Heart tap. Check that the invalid input keeps the existing preview, Generate publishes seed 12345678, the Creatures scrollbar reaches the last row, and the launch uses Friendly Fire on and Computer Assist off.

Set `KFX_DM_OFFLINE=1` and `KFX_WORLD_MENU=t250,s41,b157,v348,v121,v135,v325,v326,v1,v2,v3,b252,v3,b127` for a solo check. The touch steps choose 15 AI from the header and assign the first two Hearts. At 640×400, use `v11,v133` in place of `v135` to scroll to the last entry first. Check that the first report rejects Start and the second permits it.

For an 8v8 check, assign the first eight seats to Team 1 and the remaining eight to Team 2. Claim the first Heart, then tap 15 more in order. Run the match with each of the three map sizes and check for 16 correctly placed Hearts and zero alliance errors.

For multiplayer, leave the offline switch unset, use `s41,b157` on the host and choose the advertised row from the World List on each client. Finish setup before clicking Ready on each machine. Check both a cold map download and a cached return, then disconnect the host after a fresh checkpoint and verify takeover, client follow and the original host's return.

For a rematch, put `@` after the launch step on each machine, then ready both humans and start again on the host. The marker waits for the lobby to return. The report driver saves the prompt and tabs in `scrshots/dm_report_0.png` through `dm_report_4.png`, plus `dm_report_5.png` if waiting on a live match. Check that the last name stays highlighted after the pointer moves away, the log shows the pin clearing to -1 on an outside click, and an early report's duration stays fixed on every tab. The second round runs the usual rule checks.

The standalone tests in `tests/world_gen` cover rules, arena generation and a host with 15 ENet test peers. Compile with assertions enabled. The lobby test includes the protocol implementation and uses real loopback sockets with stub map generation and deterministic test tickets. Link the engine compression wrappers and zlib. The test checks early and final report delivery, eliminated seat rejection, preserved rules and slots, and fresh tickets for a rematch. Run it in an isolated network namespace.

## Player Profile

Use `KFX_WORLD_MENU=t350,b96,z2,z6,z3,z6,z7,z8,z9,z4,z12` to test navigation. `b96` clicks the portrait in the main menu or opens the profile button in the lobby. Each `zN` checks the actual control under its centre and logs the action and hit ID.

| Steps | Controls |
| --- | --- |
| `z1` to `z4` | Overview, Endless, Deathmatch, Achievements |
| `z5`, `z6` | Stats, History |
| `z7` to `z9` | Opponents, teams or free for all, ruleset |
| `z10`, `z11`, `z12` | Previous page, next page, back or close |
| `z13` | Open the portrait picker |
| `z20` to `z25` | Open one of the six visible history rows |
| `z30`, `z31` | Upload image, edit current |
| `z32`, `z33` | Apply, cancel |
| `z34` to `z36` | Rotate, mirror, reset |
| `z37` to `z40` | Zoom out, zoom in, click slider centre, drag the preview |
| `z50` to `z79` | Choose a creature in row order |
| `z100` to `z115` | Click the portrait position of the specified lobby seat, starting with seat zero |

On two local machines or test copies, try `z100,z13,z3,z6,z4,z12` on a guest after receiving the host's card. The host's portrait should open a read-only overview. The edit and history clicks should both log hit zero. In a full lobby of bots and one host, `z101` must log hit zero and `z100` should still open the host's own profile. In an Endless loopback test, set `KFX_TEST_LOOPBACK=1` and `KFX_WORLD_SOCIALNET=open@30,log@50,profile:other@110` on the joining player to exercise the first online human portrait.

With `KFX_WORLD_MENU` set, `KFX_PORTRAIT_TEST` supplies a local image path to the file selection callback without opening the native dialog. Use an isolated save folder and `t350,b96,z13,z30,z39,z40,z34,z35,z32,z12` to import, adjust and save. Restart with `t350,b96,z13,z31,z33,z33,z12` to check playback and framing. The standalone test in `tests/world_gen/player_portraits.c` takes the SDL3_image test directory as its argument.

For the world test, use the two profile switches above and `KFX_WORLD_MENU=t350,s40,y732,c` with an empty save folder. After saving, restart with `t350,C`. The entry count should stay at one and time should increase. Create a second world with the same seed and check for two entries.

For a match, add `@,t400,b96,z3,z6,z20,z12,z12` after starting a scripted round with the normal report test. Verify a single victory for the host and a defeat for the opposing guest. Reopen with another nickname and check the same history. The standalone test in `tests/world_gen/player_profiles.c` also exercises early elimination, host changes, rematches, draws, forfeits and damaged files.
