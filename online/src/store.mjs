// One SQLite Durable Object owns the queue, seats, results and standings.
// Every operation runs synchronously in the same transaction as its checks.
export class Store {
  constructor(sql) {
    this.sql = sql
    this.run(`
      CREATE TABLE IF NOT EXISTS players (
        id TEXT PRIMARY KEY, name TEXT NOT NULL COLLATE NOCASE UNIQUE, created INTEGER NOT NULL,
        xp INTEGER NOT NULL DEFAULT 0, frame INTEGER NOT NULL DEFAULT 0,
        title INTEGER NOT NULL DEFAULT 0, milestones INTEGER NOT NULL DEFAULT 0
      );
      CREATE TABLE IF NOT EXISTS pictures (
        player TEXT PRIMARY KEY, picture TEXT NOT NULL
      );
      CREATE TABLE IF NOT EXISTS credentials (
        player TEXT PRIMARY KEY, salt TEXT NOT NULL, verifier TEXT NOT NULL
      );
      CREATE TABLE IF NOT EXISTS recovery_codes (
        player TEXT PRIMARY KEY, hash TEXT NOT NULL UNIQUE
      );
      CREATE TABLE IF NOT EXISTS devices (
        hash TEXT PRIMARY KEY, player TEXT NOT NULL, expires INTEGER NOT NULL
      );
      CREATE INDEX IF NOT EXISTS devices_by_player ON devices(player);
      CREATE INDEX IF NOT EXISTS session_timeout ON devices(expires);
      CREATE TABLE IF NOT EXISTS social_options (
        player TEXT PRIMARY KEY, invites INTEGER NOT NULL
      );
      CREATE TABLE IF NOT EXISTS social_live (
        device TEXT PRIMARY KEY, seen INTEGER NOT NULL
      );
      CREATE INDEX IF NOT EXISTS presence_timeout ON social_live(seen);
      CREATE TABLE IF NOT EXISTS blocks (
        owner TEXT NOT NULL, target TEXT NOT NULL, PRIMARY KEY(owner,target)
      );
      CREATE TABLE IF NOT EXISTS invitations (
        sender TEXT NOT NULL, recipient TEXT NOT NULL, lobby TEXT NOT NULL,
        nonce TEXT NOT NULL, expires INTEGER NOT NULL, PRIMARY KEY(sender,recipient)
      );
      CREATE INDEX IF NOT EXISTS invitations_to ON invitations(recipient,expires);
      CREATE INDEX IF NOT EXISTS invitation_timeout ON invitations(expires);
      CREATE TABLE IF NOT EXISTS messages (
        seq INTEGER PRIMARY KEY AUTOINCREMENT, a TEXT NOT NULL, b TEXT NOT NULL,
        sender TEXT NOT NULL, text TEXT NOT NULL, sent INTEGER NOT NULL, unread INTEGER NOT NULL
      );
      CREATE INDEX IF NOT EXISTS conversation ON messages(a,b,seq);
      CREATE TABLE IF NOT EXISTS friends (
        a TEXT NOT NULL, b TEXT NOT NULL, sender TEXT NOT NULL, PRIMARY KEY (a,b)
      );
      CREATE INDEX IF NOT EXISTS friends_by_b ON friends(b);
      CREATE TABLE IF NOT EXISTS standings (
        player TEXT NOT NULL, season INTEGER NOT NULL, rating INTEGER NOT NULL DEFAULT 1000,
        placements INTEGER NOT NULL DEFAULT 0, wins INTEGER NOT NULL DEFAULT 0,
        losses INTEGER NOT NULL DEFAULT 0, draws INTEGER NOT NULL DEFAULT 0,
        forfeits INTEGER NOT NULL DEFAULT 0, drops INTEGER NOT NULL DEFAULT 0,
        seconds INTEGER NOT NULL DEFAULT 0, worlds INTEGER NOT NULL DEFAULT 0,
        played INTEGER NOT NULL DEFAULT 0, day INTEGER NOT NULL DEFAULT 0,
        keepers INTEGER NOT NULL DEFAULT 0, heroes INTEGER NOT NULL DEFAULT 0,
        creatures INTEGER NOT NULL DEFAULT 0, gold INTEGER NOT NULL DEFAULT 0,
        xp INTEGER NOT NULL DEFAULT 0, PRIMARY KEY(player,season)
      );
      CREATE INDEX IF NOT EXISTS rating_board ON standings(season,rating DESC,player) WHERE placements>=5;
      CREATE INDEX IF NOT EXISTS day_board ON standings(season,day DESC,player);
      CREATE INDEX IF NOT EXISTS keepers_board ON standings(season,keepers DESC,player);
      CREATE INDEX IF NOT EXISTS heroes_board ON standings(season,heroes DESC,player);
      CREATE INDEX IF NOT EXISTS xp_board ON standings(season,xp DESC,player);
      CREATE TABLE IF NOT EXISTS queue (
        player TEXT PRIMARY KEY, kind TEXT NOT NULL, build TEXT NOT NULL,
        since INTEGER NOT NULL, expires INTEGER NOT NULL
      );
      CREATE INDEX IF NOT EXISTS waiting ON queue(build,since);
      CREATE INDEX IF NOT EXISTS queue_timeout ON queue(expires);
      CREATE TABLE IF NOT EXISTS arenas (
        host TEXT PRIMARY KEY, build TEXT NOT NULL, beat INTEGER NOT NULL
      );
      CREATE TABLE IF NOT EXISTS games (
        id TEXT PRIMARY KEY, kind TEXT NOT NULL, build TEXT NOT NULL, season INTEGER NOT NULL,
        host TEXT NOT NULL, owner TEXT NOT NULL, address TEXT NOT NULL, seed INTEGER NOT NULL,
        phase TEXT NOT NULL, created INTEGER NOT NULL, heartbeat INTEGER NOT NULL,
        started INTEGER, ended INTEGER, winner INTEGER, reason TEXT, seconds INTEGER
      );
      CREATE UNIQUE INDEX IF NOT EXISTS host_busy ON games(host) WHERE ended IS NULL;
      CREATE INDEX IF NOT EXISTS timeout ON games(heartbeat) WHERE ended IS NULL;
      CREATE TABLE IF NOT EXISTS seats (
        game TEXT NOT NULL, n INTEGER NOT NULL, player TEXT NOT NULL, name TEXT NOT NULL,
        ticket TEXT, delta INTEGER, career_delta INTEGER, xp INTEGER, PRIMARY KEY(game,n)
      );
      CREATE UNIQUE INDEX IF NOT EXISTS busy ON seats(player) WHERE ticket IS NOT NULL;
      CREATE INDEX IF NOT EXISTS previous ON seats(player,game);
      CREATE TABLE IF NOT EXISTS worlds (
        host TEXT PRIMARY KEY, run TEXT NOT NULL, build TEXT NOT NULL,
        beat INTEGER NOT NULL, serial INTEGER NOT NULL, free INTEGER NOT NULL
      );
      CREATE TABLE IF NOT EXISTS owners (
        player TEXT NOT NULL, host TEXT NOT NULL, seatkey TEXT NOT NULL UNIQUE,
        PRIMARY KEY(player,host)
      );
      CREATE TABLE IF NOT EXISTS visits (
        player TEXT PRIMARY KEY, host TEXT NOT NULL, ticket TEXT UNIQUE NOT NULL,
        expires INTEGER NOT NULL, ready INTEGER NOT NULL DEFAULT 0, baseline TEXT
      );
      CREATE INDEX IF NOT EXISTS here ON visits(host);
      CREATE INDEX IF NOT EXISTS visit_timeout ON visits(expires);
      CREATE TABLE IF NOT EXISTS counters (
        host TEXT NOT NULL, world TEXT NOT NULL, seat INTEGER NOT NULL, high TEXT NOT NULL,
        PRIMARY KEY(host,world,seat)
      );
      CREATE TABLE IF NOT EXISTS dungeons (
        player TEXT NOT NULL, host TEXT NOT NULL, world TEXT NOT NULL, season INTEGER NOT NULL,
        updated INTEGER NOT NULL, day INTEGER NOT NULL, played INTEGER NOT NULL,
        keepers INTEGER NOT NULL, heroes INTEGER NOT NULL, creatures INTEGER NOT NULL,
        gold INTEGER NOT NULL, xp INTEGER NOT NULL,
        PRIMARY KEY(player,host,world,season)
      );
    `)
  }

  run(query, ...params) { return this.sql.exec(query, ...params) }
  all(query, ...params) { return [...this.run(query, ...params)] }
  one(query, ...params) { return this.all(query, ...params)[0] }

  stats(player, season) {
    let row = this.one('SELECT * FROM standings WHERE player=? AND season=?', player, season)
    if (!row) {
      this.run('INSERT INTO standings(player,season) VALUES(?,?)', player, season)
      row = this.one('SELECT * FROM standings WHERE player=? AND season=?', player, season)
    }
    return row
  }

  // Idempotent ledger-level milestones. Only the trusted match and world
  // transactions call this method. No API accepts an XP amount from players.
  credit(player, season, base) {
    const s = this.stats(player, 0)
    const { milestones } = this.one('SELECT milestones FROM players WHERE id=?', player)
    let flags = milestones
    const goals = [s.wins, s.placements >= 5, s.wins >= 25, s.keepers, s.heroes >= 100, s.played >= 3600]
    let xp = base
    goals.forEach((met, i) => {
      if (met && !(flags & (1 << i))) {
        flags |= 1 << i
        xp += 50
      }
    })
    this.run('UPDATE players SET xp=xp+?, milestones=? WHERE id=?', xp, flags, player)
    this.run('UPDATE standings SET xp=xp+? WHERE player=? AND season IN (0,?)', xp, player, season)
    return xp
  }
}
