# Deathmatch test settings

Use disposable game data and an isolated network for multiplayer checks.

| Setting | Behaviour |
| --- | --- |
| `KFX_WORLD_MENU` | Comma-separated frontend steps. `bN` clicks the enabled button with ID N. `v0` opens a loopback client with a test name. `v1` and `v2` send General and Team messages. `v3` logs membership, chat counts and start eligibility. `v5` holds the chat box, `v6` fills its history, `v14` fills remaining slots with bots and `v100` through `v355` tap a placed control with ID minus 100. |
| `KFX_DM_OFFLINE=1` | Open a local lobby without creating a listening socket. |
| `KFX_CHATBOX_IME=50` | Simulate a keyboard covering half the screen while typing. |
| `KFX_DM_GUEST` | Overrides the default name Guest when using `v0`. |
| `KFX_LOADING_SHOT=1` | Captures loading screens as the slowest participant advances. |
| `KFX_RULETEST=deathmatch` | On turn 100, the host checks roster roles, workers, Heart positions, factions and every alliance against the launch roster. |

Set `KFX_DM_OFFLINE=1` and `KFX_WORLD_MENU=t250,s41,b157,v348,v332,v344,v317,v318,v1,v2,v3,b252,v3,b127` for a solo check. The touch steps choose 13 AI from the header and assign the first two Hearts. Check that the first report rejects Start and the second permits it.

For multiplayer, leave the offline switch unset, use `s41,b157` on the host and choose the advertised row from the World List on each client. Finish setup before clicking Ready on each machine. Check both a cold map download and a cached return, then disconnect the host after a fresh checkpoint and verify takeover, client follow and the original host's return.

The standalone tests in `tests/world_gen` cover rules, arena generation and a host with 13 ENet test peers. Compile with assertions enabled. The lobby test includes the protocol implementation and uses real loopback sockets with stub map generation and deterministic test tickets. Run it in an isolated network namespace.
