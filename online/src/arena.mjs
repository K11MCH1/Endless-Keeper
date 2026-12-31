import { check, buildOf, matchId, modes, integer, randomHex, elo, maxWait, maxLoad, maxGame, hostTTL } from './rules.mjs'

function finish(db, game, now, phase) {
  db.run('UPDATE games SET phase=?, ended=? WHERE id=?', phase, now, game)
  db.run('UPDATE seats SET ticket=NULL WHERE game=?', game)
}

export function expire(db, now) {
  db.run('DELETE FROM queue WHERE expires<=?', now)
  db.run('DELETE FROM visits WHERE expires<=?', now)
  for (const { id } of db.all(`SELECT id FROM games WHERE ended IS NULL AND
    (heartbeat<=? OR (started IS NULL AND created<=?) OR started<=?)`, now - hostTTL, now - maxLoad, now - maxGame)) {
    finish(db, id, now, 'void')
  }
}

export function active(db, player) {
  return db.one(`SELECT g.id, g.kind, g.address, g.seed, g.build, g.phase, s.n, s.ticket
    FROM seats s JOIN games g ON g.id=s.game WHERE s.player=? AND s.ticket IS NOT NULL`, player)
}

export function available(db, player) {
  check(!active(db, player) &&
    !db.one('SELECT 1 FROM visits WHERE player=?', player) &&
    !db.one('SELECT 1 FROM queue WHERE player=?', player), 'busy', 409)
}

// Distinguish zero matching servers from servers that are finishing a game.
// An old build or a removed registry entry must not keep a queue alive.
export function capacity({ db, hosts, now }, build) {
  const live = db.all(`SELECT a.host, g.id FROM arenas a
    LEFT JOIN games g ON g.host=a.host AND g.ended IS NULL
    WHERE a.build=? AND (a.beat>? OR g.heartbeat>?)`, build, now - hostTTL, now - hostTTL)
  let busy = false
  for (const row of live) {
    if (!hosts.some(h => h.id === row.host && h.kind === 'arena')) continue
    if (!row.id) return 2
    busy = true
  }
  return +busy
}

export function queueAction(ctx, op, player, data) {
  const { db, now } = ctx
  const game = active(db, player)
  if (game) {
    const { id, kind, n, phase, build } = game
    if (phase === 'loading') return { phase, id, kind }
    const [a, b] = db.all('SELECT player,name FROM seats WHERE game=? ORDER BY n', id)
    return { phase, id, kind, build, address: game.address, ticket: game.ticket, seed: game.seed,
      seat: n, p0: a.player, p1: b.player, name0: a.name, name1: b.name }
  }
  if (op === 'cancel') db.run('DELETE FROM queue WHERE player=?', player)
  if (op === 'queue') {
    check(modes.includes(data.kind))
    const build = buildOf(data.build)
    check(capacity(ctx, build), 'offline', 409)
    const existing = db.one('SELECT kind,build FROM queue WHERE player=?', player)
    if (!existing || existing.kind !== data.kind || existing.build !== build) {
      db.run('DELETE FROM queue WHERE player=?', player)
      available(db, player)
      db.run('INSERT INTO queue VALUES(?,?,?,?,?)', player, data.kind, build, now, now + maxWait)
    }
  }
  const q = db.one('SELECT kind,since,build FROM queue WHERE player=?', player)
  if (q) {
    const servers = capacity(ctx, q.build)
    if (!servers) {
      db.run('DELETE FROM queue WHERE player=?', player)
      return { phase: 'idle' }
    }
    db.run('UPDATE queue SET expires=? WHERE player=?', now + maxWait, player)
    return { phase: 'queued', kind: q.kind, servers, waited: now - q.since }
  }
  return { phase: 'idle' }
}

function findPair(db, build, now, season) {
  const waiting = db.all(`SELECT q.player,q.kind,q.since,p.name,coalesce(s.rating,1000) AS rating
    FROM queue q JOIN players p ON q.player=p.id
    LEFT JOIN standings s ON q.player=s.player AND s.season=?
    WHERE q.build=? ORDER BY q.since,q.rowid LIMIT 120`, season, build)
  for (let i = 0; i < waiting.length; ++i) {
    const a = waiting[i]
    let best = Infinity, opponent
    for (let j = i + 1; j < waiting.length; ++j) {
      const b = waiting[j]
      if (a.kind !== b.kind) continue
      if (a.kind === 'casual') return [a, b]
      const gap = Math.abs(a.rating - b.rating)
      const range = 120 + 40 * Math.floor((now - a.since) / 10)
      if (gap <= range && gap < best) {
        opponent = b
        best = gap
      }
    }
    if (opponent) return [a, opponent]
  }
}

function claim({ db, host, now, season }, data) {
  const build = buildOf(data.build)
  const owner = matchId(data.run)
  let game = db.one('SELECT * FROM games WHERE host=? AND ended IS NULL', host.id)
  if (!game) {
    db.run(`INSERT INTO arenas VALUES(?,?,?) ON CONFLICT(host) DO UPDATE
      SET beat=excluded.beat,build=excluded.build WHERE beat<=? OR build<>excluded.build`,
      host.id, build, now, now - 15)
    const pair = findPair(db, build, now, season)
    if (!pair) return { phase: 'idle' }
    const id = randomHex(16)
    const seed = 1 + parseInt(randomHex(4), 16) % 99999999
    db.run(`INSERT INTO games (id,kind,build,season,host,owner,address,seed,phase,created,heartbeat)
      VALUES(?,?,?,?,?,?,?,?,'loading',?,?)`,
      id, pair[0].kind, build, season, host.id, owner, host.host + ':' + host.port, seed, now, now)
    pair.forEach(({ player, name }, n) => {
      db.run('DELETE FROM queue WHERE player=?', player)
      db.run('INSERT INTO seats(game,n,player,name,ticket) VALUES(?,?,?,?,?)', id, n, player, name, randomHex(8))
    })
    game = db.one('SELECT * FROM games WHERE id=?', id)
  }
  check(game.owner === owner && game.build === build, 'busy', 409)
  const seats = db.all('SELECT player,name,ticket FROM seats WHERE game=? ORDER BY n', game.id)
  return { phase: game.phase, id: game.id, kind: game.kind, port: host.port, seed: game.seed, seats }
}

function report(db, g, data, now) {
  const winner = integer(data.winner, 1, -1)
  const { reason } = data
  check(['draw', 'defeat', 'forfeit', 'disconnect'].includes(reason) && (reason === 'draw') === (winner === -1))
  if (g.phase === 'finished') {
    check(g.winner === winner && g.reason === reason, 'closed', 409)
    return { phase: 'finished' }
  }
  check(g.phase === 'playing', 'closed', 409)
  const seconds = now - g.started
  const drops = [integer(data.drop0 ?? 0, 1000), integer(data.drop1 ?? 0, 1000)]
  if (reason === 'disconnect') drops[1 - winner] = Math.max(1, drops[1 - winner])
  const players = db.all('SELECT player FROM seats WHERE game=? ORDER BY n', g.id).map(s => s.player)
  check(players.length === 2 && players[0] !== players[1])
  const ranked = g.kind === 'ranked'
  const score = winner === -1 ? 0.5 : 1 - winner
  let change = 0, careerChange = 0
  for (const season of [0, g.season]) {
    const [a, b] = players.map(p => db.stats(p, season))
    change = ranked ? elo(a, b, score) : 0
    if (season === 0) careerChange = change
    players.forEach((player, n) => {
      const lost = winner === 1 - n
      db.run(`UPDATE standings SET rating=rating+?,placements=placements+?,wins=wins+?,
        losses=losses+?,draws=draws+?,forfeits=forfeits+?,drops=drops+?,seconds=seconds+?
        WHERE player=? AND season=?`, n ? -change : change, +ranked, +(n === winner), +lost, +(winner === -1),
        +(lost && reason === 'forfeit'), drops[n], seconds, player, season)
    })
  }
  players.forEach((player, n) => {
    const quit = winner === 1 - n && (reason === 'disconnect' || reason === 'forfeit')
    const base = (winner === n ? 80 : winner === -1 ? 60 : 40) / (ranked ? 1 : 2)
    const xp = db.credit(player, g.season, quit || seconds < 60 ? 0 : base)
    db.run('UPDATE seats SET delta=?,career_delta=?,xp=? WHERE game=? AND n=?',
      n ? -change : change, n ? -careerChange : careerChange, xp, g.id, n)
  })
  db.run('UPDATE games SET winner=?,reason=?,seconds=? WHERE id=?', winner, reason, seconds, g.id)
  finish(db, g.id, now, 'finished')
  return { phase: 'finished' }
}

export function arenaAction(ctx, op, data) {
  const { db, host, now } = ctx
  check(host?.kind === 'arena', 'forbidden', 403)
  if (op === 'arena/claim') return claim(ctx, data)
  const game = db.one('SELECT * FROM games WHERE id=? AND host=? AND owner=?',
    matchId(data.id), host.id, matchId(data.run))
  check(game, 'unassigned', 403)
  if (op === 'arena/result') return report(db, game, data, now)
  if (op === 'arena/abort' && game.phase === 'void') return { phase: 'void' }
  check(game.ended === null, 'closed', 409)
  let phase = game.phase
  if (op === 'arena/abort') {
    finish(db, game.id, now, 'void')
    return { phase: 'void' }
  } else if (op === 'arena/ready') {
    check(phase === 'loading' || phase === 'ready')
    phase = 'ready'
  } else if (op === 'arena/start') {
    check(phase === 'ready' || phase === 'playing')
    phase = 'playing'
    db.run('UPDATE games SET started=coalesce(started,?) WHERE id=?', now, game.id)
  } else check(op === 'arena/heartbeat')
  db.run('UPDATE games SET phase=?,heartbeat=? WHERE id=?', phase, now, game.id)
  db.run('UPDATE arenas SET beat=? WHERE host=? AND beat<=?', now, host.id, now - 15)
  return { phase }
}
