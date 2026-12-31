# Endless Keeper Online

Online is optional. Opening the welcome screen, choosing **Skip** and playing locally require no account or connection. Players can register later from the main menu portrait under **Online**, or from **Multiplayer → My Stats**.

This directory contains the account service and the dedicated game supervisor. There are two independent steps to bringing it online.

1. Publish the **endless-keeper-online** Worker for accounts, profiles, friends, rewards, match history and leaderboards.
2. Register and run trusted game servers to enable **Play**. Each arena runs one two-player game at a time. Each world hosts one persistent Endless map.

The existing World List hub has its own deployment. Leave its code, routes, settings and storage unchanged. A normal public or LAN game cannot submit results.

## Account service

The production configuration is [wrangler.jsonc](wrangler.jsonc). Its entry point is [src/index.mjs](src/index.mjs). The `LEAGUE` binding points to the SQLite-backed `League` Durable Object named `global-v1`. Keep this class, object name and migration history stable across upgrades. The service creates its tables on first use. No D1 database, player-facing API key or game-server credential is needed for registration. See [Cloudflare's storage API](https://developers.cloudflare.com/durable-objects/api/sqlite-storage-api/) and [Durable Object migrations](https://developers.cloudflare.com/durable-objects/reference/durable-objects-migrations/).

Before publishing, check the target account, Worker name, workers.dev subdomain and usage limits. This build expects `https://endless-keeper-online.endless-keeper.workers.dev`. Another deployment needs a client built with the corresponding `EK_ONLINE_ORIGIN` HTTPS origin. Only an explicit local loopback test can override it at runtime.

From this directory, an authorized operator with Wrangler configured for that account can [deploy the Worker](https://developers.cloudflare.com/workers/wrangler/commands/workers/) with the following command.

```sh
wrangler deploy --config wrangler.jsonc
```

Use the top-level configuration for this service. The separate configuration in `test/` is for local tests only. Never deploy it. After publishing, check that the Worker URL matches the compiled origin. A read-only availability check sends a JSON POST with a sample name to `/v1/account`. A successful response contains `ok: 1`, an existence flag and a salt. This call creates no player. The service has no web sign-up page.

### What the service keeps

* A public username, generated player ID, creation time, Online statistics, XP, achievements and equipped cosmetics. A player may explicitly share a cropped portrait including animation. The original file, metadata, local career and saves stay on the device.
* Private credentials consist of a per-account salt and a one-way verifier. The game derives the login proof locally using [Monocypher Argon2id](https://monocypher.org/manual/argon2) with 19 MiB, two passes and one lane. See the [OWASP password storage guidance](https://cheatsheetseries.owasp.org/cheatsheets/Password_Storage_Cheat_Sheet.html). Treat the derived proof as a password. Send it only over HTTPS. Never log bodies, authorization headers, session identifiers or server configuration.
* Sessions use random bearer credentials. The service stores their digests, allows up to 12 active sessions and expires them after one day or 30 days with **Remember login**. The client only saves a remembered session. It uses Windows user data protection or an owner-only file on Unix. A session belongs to the service origin and save folder. Keep `online-session.dat` out of shared backups.
* Friends, requests, per-player histories, matchmaking reservations and server-verified results live in the same database. Statistics and cosmetics are visible to signed-in players. Individual histories and session counts are private. Requests are throttled in memory. The application does not store network addresses of players in the account database.

A username is public and fixed. Choose a pseudonym. No email address is collected. An offline logout removes the local session. Once connected, **Account → Log out other devices** revokes remaining sessions.

### Social

The existing SQLite Durable Object adds Social tables when it starts. Update the Online Worker before distributing a Social-enabled game. Keep the existing binding and data. An older Worker cannot handle the new authenticated `/v1/social` route.

Signed-in menus report presence. Availability expires after 30 seconds without an update. Friends can exchange messages and invite each other to discoverable Deathmatch lobbies. The service stores invitation preferences, blocks and the most recent 50 messages per friendship. Messages are readable by the service. Removing or blocking a friend deletes the thread and outstanding invitations. Invites use a one-time ID, expire after 120 seconds and identify a lobby by session and generation. The recipient resolves it through local discovery or the configured World List.

Compatible hosts advertise their public Online ID in the build label and optional LAN and ping fields for World List filtering. Treat this as a display hint. The service separately enforces blocks on friend requests, private chat and invitations. Friends see the cropped thumbnail shared from Account, including animation. Private local files stay on the device.

### Account recovery

Update the Online Worker before distributing the new client. The existing Durable Object adds the `recovery_codes` table on startup. Keep the existing binding and database. Older accounts can obtain a code from **Account → Recovery code** after signing in and confirming the current password.

Registration returns a 13-character code once. It uses 32 symbols for 65 bits of randomness. The game displays four, five and four characters separated by hyphens. Input ignores case, spaces and hyphens. Previously issued 32-character hexadecimal codes still work until replaced or redeemed. Only its digest and player ID are stored. Never log a code or share the plain-text export. The code is separate from the login proof, public ID and session. **Losing both the code and the password means the account cannot be recovered.**

* `recovery/lookup` accepts a code, reveals the username and supplies a fresh salt. It gives no session. Cancelling here leaves the code usable.
* `recovery/reset` rechecks the code, updates the password verifier, revokes every login and replaces the code in one transaction. The player then logs in normally.
* `recovery/replace` requires a live player session and that player's current password proof. The old code immediately expires.

These routes share a per-origin attempt limit. An older game ignores the new registration field. The account check advertises support with `recovery: 1`. An older service can still register players but cannot issue or redeem codes.

## Trusted game servers

Use Python 3.10 or later, a dedicated game installation for each active slot, a private directory outside that installation and the repository, and a reachable UDP endpoint. On Windows use the 32-bit executable for headless software rendering. Use a supported Linux build on Linux. The supervisor disables port forwarding and public hub discovery. Provision networking separately.

Choose a unique slot ID, display name, public DNS name or IPv4 address, UDP port and game build. The build is `ek1-` followed by the engine's release number. The examples use release 44.1 and illustrative paths. Replace them with real installation paths, the operator's endpoints and the correct Worker origin. Never use a personal game installation or a personal save directory.

```sh
python3 host/host.py init /srv/ek-private/arena.json \
  --kind arena --id arena1 --name "Arena One" --game /srv/ek-arena/keeperfx \
  --host arena.example.org --port 5601 --build ek1-45 \
  --url https://endless-keeper-online.endless-keeper.workers.dev
python3 host/host.py init /srv/ek-private/world.json \
  --kind world --id world1 --name "The Depths" --game /srv/ek-world/keeperfx \
  --host world.example.org --port 5602 --build ek1-45 --seed 73041926 \
  --url https://endless-keeper-online.endless-keeper.workers.dev
```

Each `init` creates a private supervisor configuration and a separate `*.registry.json` with the endpoint and a digest of the server credential. Restrict the directory to the service user. Never upload the supervisor configuration. Combine the registry entries for all approved hosts into a new file.

```sh
python3 host/host.py registry /srv/ek-private/servers.json \
  /srv/ek-private/arena.registry.json /srv/ek-private/world.registry.json
```

Set the **endless-keeper-online** Worker's [secret](https://developers.cloudflare.com/workers/configuration/secrets/) named `EK_SERVERS` to the JSON array in `servers.json`. A missing value means registration works with no game servers. Update the full array when adding, rotating or removing hosts. Use a new output filename when rebuilding it. Hosts do not need Cloudflare credentials.

Run each slot separately, using its private configuration.

```sh
python3 host/host.py run /srv/ek-private/arena.json
python3 host/host.py run /srv/ek-private/world.json
```

For an arena, `--once` exits after one assignment. The arena waits for compatible players before starting the game. The example world saves to the adjacent `world.world` directory. Back it up and keep the world ID, slot and save together. A crashed host may have an active lease for up to a minute. Allow it to expire before restarting. A published but empty service displays the unavailable-server state.

The supervisor exchanges only short-lived assignments, public player cards and game observations with the dedicated process. It sends reports over authenticated HTTPS. Players never submit wins, XP, ratings or counter values. A trusted host controls outcomes for its own slot, so only enroll hosts under operator control.

## Progress and ranking

Online tracks one level across both modes, with separate statistics, histories and milestones. The service keeps lifetime standings and a fresh set for each calendar quarter in UTC. The first sample of a dungeon establishes its baseline. Existing saves, time spent away, AI takeovers and replayed counters cannot be imported for XP.

| Activity | Account XP |
| --- | ---: |
| Ranked win, draw, loss | 80, 60, 40 |
| Casual win, draw, loss | 40, 30, 20 |
| Endless time in a human seat | 1 per minute |
| Endless kills | 1 per 10 heroes, 10 per keeper |
| Endless days advanced | 2 per day |
| Each one-time milestone | 50 |

No base match XP is awarded for rounds under 60 seconds or for a losing surrender or disconnect. Milestones can still unlock. Deathmatch milestones are one win, five ranked matches and 25 wins. Endless milestones are one keeper, 100 heroes and one hour. The next level requires `100 × current level²` total XP. Levels 2, 5 and 10 unlock frames and titles. Finishing a season with a rank permanently unlocks that tier's cosmetics and those below it.

* Ranked matches start each player at 1000 Elo. Five results qualify a player for the rated board. Each pair has equal and opposite changes, using K = 48 while either player is placing, then 32. Ratings are bounded from 0 to 4000. The change shown in history follows the selected season or career.
* The seven tiers are Imp, Goblin, Troll, Warlock, Dark Knight, Dragon and Horned Reaper. Their lower thresholds are 0, 800, 1000, 1200, 1400, 1600 and 1800.
* Casual games count for statistics and milestones. They leave ratings and placement counts alone. The two queues match compatible game builds. Ranked matchmaking broadens the allowed rating gap as the wait grows.
* An assigned arena waits for both players to load. A dropped player can reclaim their seat. A player still absent one minute after the server detects the drop loses to a connected opponent. Both missing at timeout, a failed load or a lost referee voids the game. The coordinator accepts one final outcome for each assignment.
* Leaderboards support current, historical and all-time views, globally or with accepted friends. Endless boards compare highest day reached through verified progress, keepers defeated and heroes killed. The XP board covers both modes.

## Local tests

Use Node.js 24, Python 3.10+ and a local installation of workerd with esbuild available. Run these from the directory containing this guide.

```sh
node --test test/league.test.mjs
python3 -B -m unittest discover -s test -p test_host.py
workerd test ./test/wrangler.jsonc
```

The Node suite uses temporary SQLite storage. The workerd suite runs the actual Worker entry point with an isolated SQLite Durable Object. The Python tests use temporary files and substitute the child process. These tests do not deploy, call the production service or start a public game.

For game integration tests, the client accepts `EK_ONLINE_URL=http://127.0.0.1:PORT` with a disposable local fixture. Forward only the local fixture's request objects to the service with an HTTPS test origin. See [test settings](../docs/test-settings.md#online). Never enable test login helpers with real accounts.

## Code map

| File | Responsibility |
| --- | --- |
| `src/index.mjs`, `src/service.mjs` | Worker binding, request limits, authentication, sessions and role checks |
| `src/store.mjs`, `src/rules.mjs` | SQLite schema, milestones, ratings, seasons, limits and portrait validation |
| `src/social.mjs` | Presence, friend search, direct messages, blocking and lobby invitations |
| `src/profiles.mjs` | Public cards, friends, rewards, ranked pages and private histories |
| `src/arena.mjs` | Matchmaking, leases, assignments, result settlement and ratings |
| `src/world.mjs` | Dungeon ownership, admission, baselines and verified gains |
| `host/host.py` | Operator provisioning, registry assembly and dedicated game supervision |
