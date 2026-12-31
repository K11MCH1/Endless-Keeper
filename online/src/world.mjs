import { buildOf, check, hostTTL, integer, matchId, pageSize, randomHex, slotOf, ticketOf } from './rules.mjs'
import { available, capacity } from './arena.mjs'

const counters = ['played', 'day', 'keepers', 'heroes', 'creatures', 'gold']

// Only credit counters that advanced while this account occupied a human
// dungeon on this host. First contact, reconnects and restored saves must
// never import old progress or award the same work twice.
function sample({ db, host, now, season }, reading, seen) {
  const ticket = ticketOf(reading.ticket)
  const visit = db.one('SELECT * FROM visits WHERE host=? AND ticket=? AND ready=1', host.id, ticket)
  if (!visit) return // The game may still have a connection closing.
  const world = ticketOf(reading.world)
  const seat = integer(reading.seat, 103)
  check(!seen.has(ticket) && !seen.has(seat))
  seen.add(ticket)
  seen.add(seat)
  const before = db.one('SELECT high FROM counters WHERE host=? AND world=? AND seat=?', host.id, world, seat)
  const high = before ? JSON.parse(before.high) : {}
  const current = { world, seat, at: now }
  const prev = visit.baseline && JSON.parse(visit.baseline)
  const same = prev && prev.seat === seat && prev.world === world && now - prev.at < hostTTL
  const d = {}
  for (const key of counters) {
    const value = current[key] = integer(reading[key], 0xffffffff)
    d[key] = same && before ? Math.max(0, value - Math.max(prev[key], high[key])) : 0
    high[key] = Math.max(high[key] || 0, value)
  }
  db.run('INSERT OR REPLACE INTO counters VALUES(?,?,?,?)', host.id, world, seat, JSON.stringify(high))
  db.run('UPDATE visits SET baseline=?, expires=? WHERE ticket=?', JSON.stringify(current), now + hostTTL, ticket)
  if (!same || !counters.some(key => d[key])) return
  const player = visit.player
  const lifetime = db.stats(player, 0)
  db.stats(player, season)
  // Carry fractional minutes and kills forward across submissions.
  const every = (key, n) => Math.floor((lifetime[key] + d[key]) / n) - Math.floor(lifetime[key] / n)
  const base = every('played', 60) + every('heroes', 10) + d.keepers * 10 + d.day * 2
  for (const s of [0, season]) {
    const old = db.one('SELECT day FROM dungeons WHERE player=? AND host=? AND world=? AND season=?',
      player, host.id, world, s)
    const day = (old?.day ?? 0) + d.day
    db.run(`INSERT INTO dungeons VALUES(?,?,?,?,?,?,?,?,?,?,?,0)
      ON CONFLICT(player,host,world,season) DO UPDATE SET updated=excluded.updated, day=excluded.day,
        played=played+excluded.played, keepers=keepers+excluded.keepers, heroes=heroes+excluded.heroes,
        creatures=creatures+excluded.creatures, gold=gold+excluded.gold`,
      player, host.id, world, s, now, day, d.played, d.keepers, d.heroes, d.creatures, d.gold)
    db.run(`UPDATE standings SET day=max(day,?),played=played+?,keepers=keepers+?,heroes=heroes+?,
        creatures=creatures+?,gold=gold+?,worlds=worlds+? WHERE player=? AND season=?`,
      day, d.played, d.keepers, d.heroes, d.creatures, d.gold, +!old, player, s)
  }
  const xp = db.credit(player, season, base)
  db.run('UPDATE dungeons SET xp=xp+? WHERE player=? AND host=? AND world=? AND season IN (0,?)',
    xp, player, host.id, world, season)
}

export function worldSync(ctx, data) {
  const { db, host, now } = ctx
  check(host?.kind === 'world', 'forbidden', 403)
  const run = matchId(data.run)
  const build = buildOf(data.build)
  const serial = integer(data.serial, 0x7fffffff, 1)
  const free = integer(data.free, 100)
  const prior = db.one('SELECT * FROM worlds WHERE host=?', host.id)
  if (prior && prior.run !== run) {
    check(prior.beat <= now - hostTTL, 'busy', 409)
    db.run('DELETE FROM visits WHERE host=?', host.id)
  }
  if (prior?.run !== run || serial > prior.serial) {
    check(Array.isArray(data.accepted) && data.accepted.length <= 100 &&
      Array.isArray(data.samples) && data.samples.length <= 100)
    db.run('INSERT OR REPLACE INTO worlds VALUES(?,?,?,?,?,?)', host.id, run, build, now, serial, free)
    for (const t of data.accepted) db.run('UPDATE visits SET ready=1 WHERE host=? AND ticket=? AND ready=0',
      host.id, ticketOf(t))
    const seen = new Set()
    for (const reading of data.samples) {
      check(reading && typeof reading === 'object')
      sample(ctx, reading, seen)
    }
    // A gap ends this interval even if the account rejoins before expiry.
    for (const { ticket } of db.all('SELECT ticket FROM visits WHERE host=? AND baseline IS NOT NULL', host.id)) {
      if (!seen.has(ticket)) db.run('UPDATE visits SET baseline=NULL WHERE ticket=?', ticket)
    }
  }
  const seats = db.all(`SELECT v.player,p.name,v.ticket,o.seatkey FROM visits v JOIN players p
    ON v.player=p.id JOIN owners o ON o.player=v.player AND o.host=v.host
    WHERE v.host=? ORDER BY v.player`, host.id)
  return { seats, port: host.port }
}

export function worldAction(ctx, op, player, data) {
  const { db, hosts, now } = ctx
  const build = buildOf(data.build)
  const mine = db.one('SELECT * FROM visits WHERE player=?', player)
  const returning = new Set(db.all('SELECT DISTINCT host FROM dungeons WHERE player=? AND season=0',
    player).map(row => row.host))
  const live = db.all(`SELECT w.host,w.free,count(v.ticket) AS used,
    count(CASE WHEN v.baseline IS NULL THEN v.ticket END) AS waiting
    FROM worlds w LEFT JOIN visits v ON v.host=w.host
    WHERE w.beat>? AND w.build=? GROUP BY w.host ORDER BY w.host`, now - hostTTL, build)
    .map(w => {
      const host = hosts.find(h => h.id === w.host && h.kind === 'world')
      return host && { id: w.host, name: host.name, free: Math.max(0, Math.min(w.free - w.waiting, 100 - w.used)),
        mine: +(mine?.host === w.host || returning.has(w.host)) }
    }).filter(Boolean)
  if (op === 'worlds') {
    const page = integer(data.page ?? 0, 9999)
    return { servers: capacity(ctx, build), items: live.slice(page * pageSize, (page + 1) * pageSize), more: +(live.length > (page + 1) * pageSize) }
  }
  if (op === 'world/leave') {
    db.run('DELETE FROM visits WHERE player=? AND baseline IS NULL', player)
    return { phase: 'idle' }
  }
  check(op === 'world/join')
  const id = slotOf(data.host)
  const world = live.find(w => w.id === id)
  check(world, 'unavailable', 409)
  if (!mine) {
    available(db, player)
    check(world.free > 0 || world.mine, 'full', 409)
    db.run('INSERT OR IGNORE INTO owners VALUES(?,?,?)', player, id, randomHex(8))
    db.run('INSERT INTO visits(player,host,ticket,expires) VALUES(?,?,?,?)', player, id, randomHex(8), now + 120)
  } else {
    check(mine.host === id, 'busy', 409)
    if (mine.ready) {
      const host = hosts.find(h => h.id === id)
      return { phase: 'ready', address: host.host + ':' + host.port, ticket: mine.ticket }
    }
  }
  return { phase: 'waiting' }
}
