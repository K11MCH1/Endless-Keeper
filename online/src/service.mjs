import { Refusal, check, digest, field, integer, nameOf, randomHex, seasonAt, slotOf, ticketOf } from './rules.mjs'
import { social } from './social.mjs'
import { Store } from './store.mjs'
import { profile, edit, friends, board, history, rankFor } from './profiles.mjs'
import { arenaAction, expire, queueAction } from './arena.mjs'
import { worldAction, worldSync } from './world.mjs'

const publicRoutes = new Set(['account', 'register', 'login', 'recovery/lookup', 'recovery/reset'])
const routes = new Set([...publicRoutes, 'social', 'recovery/replace', 'revoke', 'unlink', 'profile', 'edit',
  'friends', 'friend/add', 'friend/accept', 'friend/remove', 'board', 'history',
  'queue', 'status', 'cancel', 'arena/claim', 'arena/ready', 'arena/start', 'arena/heartbeat',
  'arena/abort', 'arena/result', 'worlds', 'world/join', 'world/leave', 'world/sync', 'world/card'])
const maximum = 68 * 1024

function response(body, status = 200) {
  return Response.json(body, { status, headers: {
    'Cache-Control': 'private, no-store', 'X-Content-Type-Options': 'nosniff',
    'Referrer-Policy': 'no-referrer'
  } })
}

function parseHosts(config) {
  if (!config) return []
  const hosts = JSON.parse(config)
  check(Array.isArray(hosts) && hosts.length <= 512)
  const keys = new Set(), names = new Set()
  for (const h of hosts) {
    slotOf(h.id)
    nameOf(h.name)
    integer(h.port, 65535, 1)
    field(h.host, /^[a-zA-Z0-9][a-zA-Z0-9.-]{0,65}$/)
    field(h.hash, /^[a-f0-9]{64}$/)
    check(['arena', 'world'].includes(h.kind) && !keys.has(h.hash) && !names.has(h.id))
    keys.add(h.hash)
    names.add(h.id)
  }
  return hosts
}

async function jsonBody(req) {
  check(req.headers.get('Content-Type')?.split(';')[0] === 'application/json', 'invalid', 415)
  check(req.body && Number(req.headers.get('Content-Length') ?? 0) <= maximum, 'size', 413)
  const reader = req.body.getReader()
  const utf8 = new TextDecoder('utf-8', { fatal: true })
  let total = 0, text = ''
  try {
    for (;;) {
      const { value, done } = await reader.read()
      if (done) break
      total += value.byteLength
      if (total > maximum) {
        await reader.cancel()
        throw new Refusal('size', 413)
      }
      text += utf8.decode(value, { stream: true })
    }
    const data = JSON.parse(text + utf8.decode())
    check(data && typeof data === 'object' && !Array.isArray(data))
    return data
  } catch (e) {
    if (e instanceof Refusal) throw e
    throw new Refusal('invalid')
  }
}

// The game runs Monocypher Argon2id with this account's random salt on a
// background thread. Its derived key is a secret sent over HTTPS. Retain
// only a one-way verifier, so the database is not itself a login token.
function username(value) {
  const name = nameOf(value)
  check(name === value && name.length >= 3, 'username')
  return name
}

async function passwordProof(data) {
  const salt = field(data.salt, /^[a-f0-9]{32}$/)
  const key = field(data.proof, /^[a-f0-9]{64}$/)
  return { salt, verifier: await digest('ek1:' + salt + ':' + key) }
}

function verifyPassword(existing, auth) {
  const bytes = new TextEncoder()
  const valid = crypto.subtle.timingSafeEqual(bytes.encode(existing?.verifier ?? '0'.repeat(64)), bytes.encode(auth.verifier))
  check(existing && valid && existing.salt === auth.salt, 'credentials', 401)
}

// 32 equally likely symbols, without 0, 1, I or O. Thirteen symbols carry 65 random bits.
const codeAlphabet = '23456789abcdefghjklmnpqrstuvwxyz'

function recoveryCode(value) {
  check(typeof value === 'string' && value.length <= 63, 'code', 400)
  const code = value.replace(/[ -]/g, '').toLowerCase()
  // Continue to accept saved codes from the original hex format.
  check((code.length === 13 && [...code].every(c => codeAlphabet.includes(c))) ||
    /^[a-f0-9]{32}$/.test(code), 'code', 400)
  return code
}

async function newCode() {
  const code = Array.from(crypto.getRandomValues(new Uint8Array(13)), byte => codeAlphabet[byte & 31]).join('')
  return { code, codeHash: await digest('ek-recovery:' + code) }
}

async function identity(req, op, data) {
  if (op === 'account') return {}
  if (op === 'recovery/lookup' || op === 'recovery/reset') {
    const lookup = await digest('ek-recovery:' + recoveryCode(data.code))
    if (op === 'recovery/lookup') return { lookup }
    return { lookup, ...await passwordProof(data), ...await newCode() }
  }
  if (op === 'register' || op === 'login') {
    const name = username(data.name)
    const device = randomHex(32)
    return { name, device, hash: await digest(device), ...await passwordProof(data),
      ...(op === 'register' ? await newCode() : {}) }
  }
  const token = field(req.headers.get('Authorization'), /^Bearer [a-f0-9]{64}$/).slice(7)
  const hash = await digest(token)
  if (op === 'recovery/replace') return { hash, ...await passwordProof(data), ...await newCode() }
  return { hash }
}

function issueCode(db, player, auth) {
  db.run(`INSERT INTO recovery_codes(player,hash) VALUES(?,?)
    ON CONFLICT(player) DO UPDATE SET hash=excluded.hash`, player, auth.codeHash)
  return { code: auth.code }
}

// Identifying the account grants no session. A cancelled reset leaves the
// code usable. Recheck it inside the same transaction as every credential change.
function recover(db, op, auth) {
  const owner = db.one(`SELECT p.id,p.name,c.salt FROM recovery_codes r
    JOIN players p ON p.id=r.player JOIN credentials c ON c.player=p.id WHERE r.hash=?`, auth.lookup)
  check(owner, 'code', 400)
  if (op === 'recovery/lookup') return { name: owner.name, salt: randomHex(16) }
  check(auth.salt !== owner.salt)
  db.run('UPDATE credentials SET salt=?,verifier=? WHERE player=?', auth.salt, auth.verifier, owner.id)
  db.run('DELETE FROM devices WHERE player=?', owner.id)
  return { name: owner.name, ...issueCode(db, owner.id, auth) }
}

function account({ db, now }, op, data, auth) {
  const name = username(data.name)
  const existing = db.one(`SELECT p.id,c.salt,c.verifier FROM players p
    JOIN credentials c ON p.id=c.player WHERE p.name=?`, name)
  if (op === 'account') return { recovery: 1, social: 1, exists: +!!existing, salt: existing?.salt ?? randomHex(16) }
  let id
  if (op === 'register') {
    check(!existing, 'taken', 409)
    do { id = randomHex(4).toUpperCase() } while (db.one('SELECT 1 FROM players WHERE id=?', id))
    db.run('INSERT INTO players(id,name,created) VALUES(?,?,?)', id, name, now)
    db.run('INSERT INTO credentials VALUES(?,?,?)', id, auth.salt, auth.verifier)
  } else {
    verifyPassword(existing, auth)
    id = existing.id
  }
  const remember = integer(data.remember ?? 0, 1)
  // Bound the number of live sessions without locking the owner out.
  db.run(`DELETE FROM devices WHERE player=? AND rowid NOT IN
    (SELECT rowid FROM devices WHERE player=? ORDER BY rowid DESC LIMIT 11)`, id, id)
  db.run('INSERT INTO devices VALUES(?,?,?)', auth.hash, id, now + (remember ? 30 * 86400 : 86400))
  return id
}

function perform(ctx, op, data, auth) {
  const { db, now, host } = ctx
  expire(db, now)
  if (op.startsWith('arena/')) return arenaAction(ctx, op, data)
  if (op === 'world/sync') return worldSync(ctx, data)
  if (op === 'world/card') {
    check(host?.kind === 'world', 'forbidden', 403)
    const seat = db.one('SELECT player FROM visits WHERE host=? AND ticket=?', host.id, ticketOf(data.ticket))
    // Cancellation between roster and portrait requests is a normal race.
    return seat ? { card: profile(ctx, '', { id: seat.player, season: 0 }) } : {}
  }
  check(!host, 'forbidden', 403)
  db.run('DELETE FROM devices WHERE expires<=?', now)
  if (op === 'account') return account(ctx, op, data, auth)
  if (auth.lookup) return recover(db, op, auth)
  if (auth.device) {
    const id = account(ctx, op, data, auth)
    const recovery = op === 'register' ? issueCode(db, id, auth) : {}
    return { ...profile(ctx, id), device: auth.device, ...recovery }
  }
  const player = db.one('SELECT player FROM devices WHERE hash=?', auth.hash)?.player
  check(player, 'unauthorized', 401)
  switch (op) {
    case 'recovery/replace':
      verifyPassword(db.one('SELECT salt,verifier FROM credentials WHERE player=?', player), auth)
      return issueCode(db, player, auth)
    case 'revoke':
      db.run('DELETE FROM devices WHERE player=? AND hash<>?', player, auth.hash)
      return profile(ctx, player)
    case 'unlink':
      db.run('DELETE FROM devices WHERE hash=?', auth.hash)
      return {}
    case 'social': return social(ctx, player, auth.hash, data)
    case 'profile': return profile(ctx, player, data)
    case 'edit': return edit(ctx, player, data)
    case 'board': return { ...board(ctx, player, data), rank: rankFor(ctx, player, data) }
    case 'history': return { ...history(ctx, player, data), rank: rankFor(ctx, player, { season: data.season ?? 0 }) }
    case 'friends': case 'friend/add': case 'friend/accept': case 'friend/remove':
      return friends(ctx, op, player, data)
    case 'queue': case 'status': case 'cancel': {
      const assignment = queueAction(ctx, op, player, data)
      if (assignment.ticket) {
        assignment.profile = profile(ctx, player, { season: 0 })
        assignment.opponent = profile(ctx, player,
          { id: assignment.seat === 0 ? assignment.p1 : assignment.p0, season: 0 })
      }
      return assignment
    }
    case 'worlds': case 'world/join': case 'world/leave': return worldAction(ctx, op, player, data)
    default: throw new Refusal('missing', 404)
  }
}

export class Service {
  constructor(storage, config = '', clock = () => Math.floor(Date.now() / 1000)) {
    this.hosts = parseHosts(config)
    this.storage = storage
    this.db = new Store(storage.sql)
    this.clock = clock
    this.limits = new Map()
  }

  // Short-lived per-origin buckets. Never persist addresses or log bodies.
  rate(ip, op, now) {
    const bucket = Math.floor(now / 60)
    if (bucket !== this.bucket) {
      this.limits.clear()
      this.bucket = bucket
    }
    const bucketName = op.startsWith('recovery/') ? 'recovery' : publicRoutes.has(op) ? op : 'general'
    const key = bucketName + ':' + ip
    const used = this.limits.get(key) ?? 0
    check(used || this.limits.size < 50000, 'slow', 429)
    const cap = { register: 8, login: 12, account: 30, recovery: 10 }[bucketName] ?? 360
    check(used < cap, 'slow', 429)
    this.limits.set(key, used + 1)
  }

  async handle(request) {
    try {
      const url = new URL(request.url)
      check(url.protocol === 'https:' && request.method === 'POST' && !url.search &&
        !request.headers.has('Origin'), 'invalid', 400)
      const op = url.pathname.slice(4)
      check(url.pathname.startsWith('/v1/') && routes.has(op), 'missing', 404)
      this.rate(request.headers.get('CF-Connecting-IP') ?? 'local', op, this.clock())
      const data = await jsonBody(request)
      if (!publicRoutes.has(op))
        check(/^Bearer [a-f0-9]{64}$/.test(request.headers.get('Authorization')), 'unauthorized', 401)
      const auth = await identity(request, op, data)
      const now = this.clock()
      const season = seasonAt(now)
      const host = this.hosts.find(h => h.hash === auth.hash)
      const ctx = { db: this.db, now, season, host, hosts: this.hosts }
      const result = this.storage.transactionSync(() => perform(ctx, op, data, auth))
      return response({ ok: 1, season, ...result })
    } catch (err) {
      if (err instanceof Refusal) return response({ ok: 0, error: err.message }, err.status)
      return response({ ok: 0, error: 'unavailable' }, 503)
    }
  }
}
