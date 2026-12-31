import {
  check, canEquip, integer, maxFriends, pageSize, playerId, portraitOf,
  rewards, seasonOf, tier, level, placementCount
} from './rules.mjs'

export function friendship(db, self, user) {
  if (self === user) return 'self'
  const f = db.one('SELECT sender FROM friends WHERE a=? AND b=?', ...[self, user].sort())
  return !f ? 'none' : !f.sender ? 'friends' : f.sender === self ? 'sent' : 'incoming'
}

function prizes({ db, season }, p) {
  const past = db.one(`SELECT max(rating) AS rating FROM standings WHERE player=?
    AND season>0 AND season<? AND placements>=?`, p.id, season, placementCount)
  return rewards(p.xp, past.rating === null ? 0 : tier({ rating: past.rating, placements: placementCount }))
}

function playerRow(db, id) {
  const p = db.one('SELECT * FROM players WHERE id=?', id)
  check(p, 'missing', 404)
  return p
}

function requests(db, player) {
  return db.one(`SELECT count(*) AS n FROM friends
    WHERE (a=? OR b=?) AND sender<>'' AND sender<>?`, player, player, player).n
}

export function rankFor(ctx, player, data) {
  const selected = seasonOf(data.season, ctx.season)
  const row = ctx.db.one('SELECT rating,placements FROM standings WHERE player=? AND season=?', player, selected)
  return { rating: row?.rating ?? 1000, placements: row?.placements ?? 0, tier: tier(row) }
}

export function profile(ctx, self, data = {}) {
  const { db, season } = ctx
  let id = playerId(data.id ?? self)
  if (data.name !== undefined) {
    check(typeof data.name === 'string' && data.name.length <= 19)
    const result = db.one('SELECT id FROM players WHERE name=?', data.name)
    check(result, 'missing', 404)
    id = result.id
  }
  const p = playerRow(db, id)
  const selected = seasonOf(data.season, season)
  const row = db.one('SELECT * FROM standings WHERE player=? AND season=?', id, selected)
  const stats = row || {}
  const picture = db.one('SELECT picture FROM pictures WHERE player=?', id)?.picture ?? ''
  const me = self === id
  const devices = me ? db.one('SELECT count(*) AS n FROM devices WHERE player=?', id).n : 0
  const pending = me ? requests(db, id) : 0
  return { ...p, ...prizes(ctx, p), picture, devices, pending, relation: friendship(db, self, id),
    tier: tier(row), stats, selected, required: placementCount }
}

export function edit(ctx, player, data) {
  const { db } = ctx
  const p = playerRow(db, player)
  const prize = prizes(ctx, p)
  check(data.name === undefined, 'invalid')
  const frame = data.frame ?? p.frame, title = data.title ?? p.title
  check(canEquip(frame, prize) && canEquip(title, prize), 'locked', 403)
  db.run('UPDATE players SET frame=?,title=? WHERE id=?', frame, title, player)
  if (data.picture !== undefined) {
    db.run('INSERT OR REPLACE INTO pictures VALUES(?,?)', player, portraitOf(data.picture))
  }
  return profile(ctx, player)
}

function list(items) {
  return { items: items.slice(0, pageSize), more: +(items.length > pageSize) }
}

export function blocked(db, a, b) {
  return !!db.one('SELECT 1 FROM blocks WHERE (owner=? AND target=?) OR (owner=? AND target=?)', a,b,b,a)
}

export function friends(ctx, op, player, data) {
  const { db } = ctx
  if (op === 'friends') {
    const offset = integer(data.page ?? 0, 9999) * pageSize
    return { pending: requests(db, player), ...list(db.all(`SELECT p.id,p.name,p.frame,p.title,p.xp,CASE WHEN f.sender=''
      THEN 'friends' WHEN f.sender=? THEN 'sent' ELSE 'incoming' END AS relation
      FROM friends f JOIN players p ON p.id=CASE WHEN f.a=? THEN f.b ELSE f.a END
      WHERE f.a=? OR f.b=? ORDER BY (relation='incoming') DESC,p.name,p.id LIMIT ? OFFSET ?`,
      player, player, player, player, pageSize + 1, offset)) }
  }
  const id = playerId(data.id)
  check(id !== player)
  playerRow(db, id)
  const [a, b] = [player, id].sort()
  check(!blocked(db, player, id), 'missing', 404)
  if (op === 'friend/remove') {
    db.run('DELETE FROM friends WHERE a=? AND b=?', a, b)
    db.run('DELETE FROM invitations WHERE (sender=? AND recipient=?) OR (sender=? AND recipient=?)', a,b,b,a)
    db.run('DELETE FROM messages WHERE a=? AND b=?', a,b)
  } else {
    const relation = friendship(db, player, id)
    if (op === 'friend/accept') {
      check(relation === 'incoming', 'missing', 404)
      db.run("UPDATE friends SET sender='' WHERE a=? AND b=?", a, b)
    } else {
      check(op === 'friend/add' && relation === 'none')
      for (const p of [player, id]) {
        check(db.one('SELECT count(*) AS n FROM friends WHERE a=? OR b=?', p, p).n < maxFriends, 'full', 409)
      }
      db.run('INSERT INTO friends VALUES(?,?,?)', a, b, player)
    }
  }
  return profile(ctx, player, { id })
}

export function board(ctx, player, data) {
  const { db, season } = ctx
  const selected = seasonOf(data.season, season)
  const metric = data.metric
  check(['rating', 'day', 'keepers', 'heroes', 'xp'].includes(metric))
  const onlyFriends = integer(data.friends ?? 0, 1)
  const offset = integer(data.page ?? 0, 9999) * pageSize
  // Only a literal from the allowlist above can be interpolated into SQL.
  const condition = metric === 'rating' ? 's.placements>=5' : 's.' + metric + '>0'
  const filter = onlyFriends ? ` AND (s.player=? OR s.player IN
    (SELECT CASE WHEN a=? THEN b ELSE a END FROM friends WHERE sender='' AND (a=? OR b=?)))` : ''
  const args = onlyFriends ? [selected, player, player, player, player] : [selected]
  const sql = `SELECT p.id,p.name,p.frame,p.title,p.xp,s.rating,s.placements,s.${metric} AS score
    FROM standings s JOIN players p ON p.id=s.player WHERE s.season=? AND ${condition}${filter}
    ORDER BY s.${metric} DESC,s.player LIMIT ? OFFSET ?`
  const rows = db.all(sql, ...args, pageSize + 1, offset)
  return { ...list(rows.map((p, i) => ({ ...p, position: offset + i + 1, tier: tier(p), level: level(p.xp) }))),
    selected, metric }
}

export function history(ctx, player, data) {
  const { db, season } = ctx
  const selected = seasonOf(data.season ?? 0, season)
  const offset = integer(data.page ?? 0, 9999) * pageSize
  if (data.kind === 'world') {
    return list(db.all(`SELECT host,world,updated,played,day,keepers,heroes,creatures,gold,xp FROM dungeons
      WHERE player=? AND season=? ORDER BY updated DESC,world,host LIMIT ? OFFSET ?`,
      player, selected, pageSize + 1, offset))
  }
  check(data.kind === 'arena')
  return list(db.all(`SELECT g.kind,g.season,g.ended,g.reason,g.seconds,op.name,op.player AS id,
    s.xp,CASE WHEN ?=0 THEN s.career_delta ELSE s.delta END AS delta,
    CASE WHEN g.winner=-1 THEN 'draw' WHEN g.winner=s.n THEN 'win' ELSE 'loss' END AS result
    FROM seats s JOIN games g ON g.id=s.game JOIN seats op ON op.game=s.game AND op.n<>s.n
    WHERE s.player=? AND g.phase='finished' AND (?=0 OR g.season=?)
    ORDER BY g.ended DESC,g.rowid DESC LIMIT ? OFFSET ?`,
    selected, player, selected, selected, pageSize + 1, offset))
}
