import test from 'node:test'
import assert from 'node:assert/strict'
import { api, smoke, register } from './smoke.mjs'
import { fixture, storage } from './sqlite.mjs'
import { Service } from '../src/service.mjs'
import { mkdtempSync, rmSync } from 'node:fs'
import { join } from 'node:path'
import { tmpdir } from 'node:os'
import { randomHex, digest, tier, elo } from '../src/rules.mjs'

test('registration, privacy, login, friends, authorization and queue', async t => {
  await smoke((await fixture(t)).dispatch)
})

async function players(t, count = 2) {
  const f = await fixture(t)
  const people = []
  for (let i = 0; i < count; ++i) {
    if (i && i % 8 === 0) f.clock.now += 60
    people.push(await register(f.post, 'Keeper' + i))
  }
  return { ...f, people, a: people[0].device, b: people[1].device }
}

async function match(f, { kind = 'ranked', build = 'test', play = true, winner = 0,
  reason = 'defeat', finish = true, seconds = 90 } = {}) {
  const { post, a, b, run, tokens, clock } = f
  await post('arena/claim', tokens.arena, { build, run })
  for (const device of [a, b]) await post('queue', device, { kind, build })
  let game = await post('arena/claim', tokens.arena, { build, run })
  for (let n = 0; n < 10 && game.phase === 'idle'; ++n) {
    clock.now += 10
    for (const device of [a, b]) await post('status', device)
    game = await post('arena/claim', tokens.arena, { build, run })
  }
  assert.equal(game.phase, 'loading')
  const payload = { id: game.id, run }
  const host = (op, fields = {}, status) => post('arena/' + op, tokens.arena, { ...payload, ...fields }, status)
  if (play) {
    await host('ready')
    await host('start')
    const start = clock.now
    while (start + seconds - clock.now > 30) {
      clock.now += 30
      await host('heartbeat')
    }
    clock.now = start + seconds
    if (finish) await host('result', { reason, winner })
  }
  return { game, host }
}

test('only the assigned host can produce one immutable result after both players load', async t => {
  const f = await players(t)
  const { post, run, tokens, a, b, clock } = f
  const { game, host } = await match(f, { play: false })
  const payload = { id: game.id, run, winner: 0, reason: 'defeat' }
  await post('arena/claim', tokens.world, { build: 'test', run }, 403)
  assert.equal((await post('arena/claim', tokens.backup, { build: 'test', run })).phase, 'idle')
  await post('arena/claim', tokens.arena, { build: 'test', run: randomHex(16) }, 409)
  await post('arena/ready', tokens.backup, payload, 403)
  await post('arena/result', a, payload, 403)
  await host('start', {}, 400)
  await host('result', payload, 409)
  assert.ok(!(await post('status', a)).ticket)
  await host('ready')
  const me = await post('status', a)
  assert.equal(me.profile.id, f.people[0].id)
  assert.equal(me.opponent.id, f.people[1].id)
  assert.equal(me.opponent.devices, 0)
  assert.equal(me.ticket, game.seats[0].ticket)
  assert.ok(!JSON.stringify(me).includes(game.seats[1].ticket))
  assert.equal((await post('cancel', b)).ticket, game.seats[1].ticket)
  await host('start')
  clock.now += 40
  await host('start')
  clock.now += 40
  await host('result', { winner: '0', reason: 'defeat' }, 400)
  await host('result', { winner: -1, reason: 'defeat' }, 400)
  await Promise.all([1, 2, 3].map(() => host('result', payload)))
  await host('result', { ...payload, winner: 1 }, 409)
  await host('abort', {}, 409)
  const winner = await post('profile', a)
  const loser = await post('profile', b, { season: 0 })
  assert.equal(winner.stats.wins, 1)
  assert.equal(loser.stats.losses, 1)
  assert.equal(winner.stats.seconds, 80)
  assert.equal(winner.stats.rating + loser.stats.rating, 2000)
  assert.equal(winner.xp, 130)
  assert.equal(loser.xp, 40)
  assert.equal(winner.tier, 0)
  assert.equal((await post('board', a, { metric: 'rating' })).items.length, 0)
  const h = await post('history', b, { kind: 'arena' })
  assert.equal(h.items.length, 1)
  assert.equal(h.items[0].result, 'loss')
  assert.equal(h.items[0].delta, -24)
  assert.equal(h.items[0].id, winner.id)
  assert.ok(!JSON.stringify(h).includes(me.ticket))
  assert.equal((await post('status', a)).phase, 'idle')
})

test('casual never affects rating, five placements unlock the board, rewards survive rollover', async t => {
  const f = await players(t, 3)
  const { post, a, b, people, clock } = f
  await match(f, { kind: 'casual', winner: 1 })
  assert.equal((await post('profile', b)).stats.rating, 1000)
  for (let i = 0; i < 5; ++i) {
    await match(f, i === 0 ? { winner: -1, reason: 'draw' } :
      i === 1 ? { reason: 'disconnect' } : i === 2 ? { reason: 'forfeit' } : {})
    const r = await post('profile', a)
    assert.equal(r.stats.placements, i + 1)
    assert.equal(!!r.tier, i === 4)
  }
  const info = await post('profile', b)
  assert.equal(info.stats.forfeits, 1)
  assert.equal(info.stats.drops, 1)
  assert.equal(info.stats.draws, 1)
  const board = data => post('board', a, { metric: 'rating', ...data })
  assert.deepEqual((await board()).items.map(p => p.id), [people[0].id, people[1].id])
  assert.equal((await board({ friends: 1 })).items.length, 1)
  await post('friend/add', b, { id: people[0].id })
  assert.equal((await board({ friends: 1 })).items.length, 1)
  await post('friend/accept', a, { id: people[1].id })
  assert.equal((await board({ friends: 1 })).items.length, 2)
  await post('friend/remove', b, { id: people[0].id })
  assert.equal((await post('friends', a)).items.length, 0)
  await post('edit', a, { title: 1, frame: 1 })
  await post('edit', a, { frame: 4 }, 403)
  clock.now = Date.UTC(2027, 0, 1) / 1000
  const reset = await post('profile', a)
  assert.equal(reset.season, 20271)
  assert.equal(reset.tier, 0)
  assert.ok(reset.best >= 3)
  assert.equal((await board()).items.length, 0)
  assert.equal((await board({ season: 0 })).items.length, 2)
  assert.equal((await board({ season: 20264 })).items.length, 2)
  assert.equal((await post('edit', a, { frame: reset.best + 3 })).frame, reset.best + 3)
  await post('edit', a, { title: 10 }, 403)
  assert.equal((await post('profile', people[2].device)).best, 0)
})

test('queue versions and kinds stay separate, heartbeats expire, a stale game awards nothing', async t => {
  const f = await players(t)
  const { post, a, b, tokens, run, clock } = f
  const claim = () => post('arena/claim', tokens.arena, { build: 'test', run })
  await claim()
  await post('arena/claim', tokens.backup, { build: 'other', run })
  await post('queue', a, { kind: 'ranked', build: 'test' })
  await post('queue', b, { kind: 'casual', build: 'test' })
  assert.equal((await claim()).phase, 'idle')
  await post('queue', b, { kind: 'ranked', build: 'other' })
  assert.equal((await claim()).phase, 'idle')
  clock.now += 25
  assert.equal((await post('status', a)).phase, 'idle')
  await post('queue', a, { kind: 'ai', build: 'test' }, 400)
  const { host } = await match(f, { finish: false })
  clock.now += 61
  assert.equal((await post('status', b)).phase, 'idle')
  await host('result', { winner: 1, reason: 'defeat' }, 409)
  assert.equal((await post('profile', b)).xp, 0)
  const next = await match(f, { play: false })
  await next.host('abort')
  await next.host('abort')
  assert.equal((await post('history', a, { kind: 'arena' })).items.length, 0)
})

test('world deltas ignore stale, duplicate, restored, pre-account and disconnected progress', async t => {
  const { post, a, b, tokens, run, clock } = await players(t)
  const build = 'test', host = 'world'
  const sync = (serial, samples = [], accepted = [], status) =>
    post('world/sync', tokens.world, { run, build, serial, free: 1, samples, accepted }, status)
  const join = (p, status) => post('world/join', p, { build, host }, status)
  await join(a, 409)
  await sync(1)
  assert.equal((await post('worlds', a, { build })).items[0].free, 1)
  assert.equal((await join(a)).phase, 'waiting')
  await join(b, 409)
  await post('queue', a, { kind: 'casual', build }, 409)
  const { ticket, player } = (await sync(2)).seats[0]
  const { card } = await post('world/card', tokens.world, { ticket })
  assert.equal(card.id, player)
  assert.equal(card.devices, 0)
  assert.equal(card.selected, 0)
  assert.equal(card.verifier, undefined)
  assert.equal((await post('world/card', tokens.world, { ticket: randomHex(8) })).card, undefined)
  await post('world/card', a, { ticket }, 403)
  await post('world/card', tokens.arena, { ticket }, 403)
  const sample = (delta, extra = {}) => ({ ticket, seat: 3, world: '0123456789abcdef',
    played: 3600 + delta, day: 100 + delta, keepers: 500 + delta, heroes: 120 + delta,
    creatures: 200 + delta, gold: 3000 + delta, ...extra })
  await sync(3, [sample(0)], [ticket])
  assert.equal((await join(a)).ticket, ticket)
  assert.equal((await post('profile', a)).xp, 0)
  clock.now += 10
  await sync(4, [sample(3)])
  await sync(4, [sample(10)])
  await sync(3, [sample(15)])
  await sync(5, [sample(-1)])
  await sync(6, [sample(3)])
  await sync(7, [sample(4), sample(5)], [], 400)
  const p = await post('profile', a)
  assert.equal(p.stats.keepers, 3)
  assert.equal(p.stats.day, 3)
  assert.equal(p.stats.played, 3)
  assert.equal(p.xp, 86)
  await sync(7)
  await sync(8, [sample(16)])
  await sync(9, [sample(17)])
  const history = await post('history', a, { kind: 'world' })
  assert.equal(history.items[0].day, 4)
  assert.equal(history.items[0].keepers, 4)
  assert.equal(history.items[0].xp, 98)
  assert.equal((await post('board', b, { metric: 'heroes' })).items[0].score, 4)
  clock.now += 65
  await sync(10, [sample(90)])
  assert.equal((await post('profile', a)).stats.keepers, 4)
  await join(b)
})

test('a device can upload a validated cropped animation, never award itself progress or equip a locked reward', async t => {
  const { post, a, b, people, clock, db } = await players(t)
  const image = Buffer.alloc(98 + 4 * 4 * 4)
  image[0] = 2
  image[1] = 4
  image.writeUInt32LE(50, 2)
  image.writeUInt32LE(90, 6)
  image.writeUInt16LE(0xffff, 108)
  const picture = image.toString('base64')
  await post('edit', a, { picture, xp: 3000, placements: 10 })
  const p = await post('profile', b, { id: people[0].id })
  assert.equal(p.picture, picture)
  const lookup = await post('social', b, { query: 'Keeper0' })
  const face = await post('social', b, { action: 'portrait', id: p.id })
  assert.equal(face.picture, picture)
  assert.equal(lookup.results[0].portrait, face.revision)
  assert.ok(!('picture' in lookup.results[0]))
  assert.equal(p.name, 'Keeper0')
  assert.equal(p.xp, 0)
  assert.equal(p.devices, 0)
  assert.ok(!('device' in p))
  image.writeUInt16LE(0xffff, 98)
  await post('edit', a, { picture: image.toString('base64') }, 400)
  image.writeUInt16LE(0, 98)
  image.writeUInt32LE(0, 6)
  await post('edit', a, { picture: image.toString('base64') }, 400)
  await post('edit', a, { picture: 'not an image' }, 400)
  await post('edit', a, { name: 'Bad\nName' }, 400)
  await post('edit', a, { frame: 2, title: 2 }, 403)
  assert.equal((await post('profile', a)).name, 'Keeper0')
  assert.ok(!db.one('SELECT * FROM devices WHERE hash=?', a))
  assert.ok(!db.one('SELECT 1 FROM credentials WHERE verifier=?', people[0].proof))
  clock.now += 300
  assert.equal((await post('edit', a, { picture: '' })).picture, '')
})

test('all tiers, placements and Elo boundaries', () => {
  for (const [rating, expected] of [[0, 1], [799, 1], [800, 2], [999, 2], [1000, 3], [1200, 4],
    [1400, 5], [1600, 6], [1799, 6], [1800, 7], [4000, 7]]) {
    const p = { rating, placements: 5 }
    assert.equal(tier(p), expected)
    assert.equal(tier({ ...p, placements: 4 }), 0)
    assert.equal(elo(p, p, 0.5), 0)
    const change = elo(p, p, 1)
    assert.ok(rating - change >= 0 && rating + change <= 4000)
  }
})

test('invalid routes, credentials, shapes and oversized payloads fail closed', async t => {
  const { dispatch, post, a } = await players(t)
  await post('arena/result', null, {}, 401)
  await post('profile', randomHex(32), {}, 401)
  await post('board', a, { metric: 'all' }, 400)
  await post('board', a, { metric: 'day', page: -1 }, 400)
  await post('board', a, { metric: 'day', season: 99991 }, 400)
  await post('profile', a, { id: {} }, 400)
  await post('submit', a, {}, 404)
  await post('profile', a, [], 400)
  await post('edit', a, { name: 'x'.repeat(70000) }, 413)
  for (const [url, headers, code] of [['http://local.invalid/v1/register', {}, 400],
    ['https://local.invalid/v1/register', { Origin: 'https://example.invalid' }, 400],
    ['https://local.invalid/v1/profile?a=b', {}, 400]]) {
    const res = await dispatch(new Request(url, { method: 'POST', headers, body: '{}' }))
    assert.equal(res.status, code)
  }
  for (let i = 0; i < 12; ++i) await post('login', null, { name: 'invalid' }, 400)
  await post('login', null, { name: 'invalid' }, 429)
})

test('leaderboard pages have stable positions and exclude accounts without qualifying results', async t => {
  const { post, a, people, db } = await players(t, 9)
  for (const p of people.slice(0, 8)) {
    db.stats(p.id, p.season)
    db.run('UPDATE standings SET placements=5 WHERE player=?', p.id)
  }
  const pages = await Promise.all([0, 1].map(page => post('board', a, { metric: 'rating', page })))
  assert.equal(pages[0].more, 1)
  assert.equal(pages[1].more, 0)
  const all = pages.flatMap(p => p.items)
  assert.deepEqual(all.map(p => p.id), people.slice(0, 8).map(p => p.id).sort())
  assert.deepEqual(all.map(p => p.position), [1, 2, 3, 4, 5, 6, 7, 8])
})

test('a name cannot be claimed twice and remembered sessions can expire or sign out', async t => {
  const { post, clock, dispatch } = await fixture(t)
  const name = 'Keeper'
  const { salt } = await post('account', null, { name })
  const proof = randomHex(32)
  const login = { name, proof, salt }
  const attempts = await Promise.all([name, name.toUpperCase()].map(n =>
    dispatch(new Request('https://local.invalid/v1/register', { method: 'POST',
      headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ ...login, name: n }) }))))
  assert.deepEqual(attempts.map(r => r.status).sort(), [200, 409])
  const first = await attempts.find(r => r.ok).json()
  const next = await post('login', null, { ...login, remember: 1 })
  clock.now += 86400
  await post('profile', first.device, {}, 401)
  assert.equal((await post('profile', next.device)).id, first.id)
  clock.now += 29 * 86400
  await post('profile', next.device, {}, 401)
  const last = await post('login', null, login)
  await post('unlink', last.device)
  await post('profile', last.device, {}, 401)
  await post('register', null, { name: 'OnlyName' }, 400)
  await post('edit', first.device, { name: 'Other' }, 401)
  await post('account', null, { name: ' ' }, 400)
})

test('a restarted coordinator retains accounts, sessions and friend requests without storing bearer keys', async t => {
  const dir = mkdtempSync(join(tmpdir(), 'keeper-online-'))
  const path = join(dir, 'league.sqlite')
  const now = Date.UTC(2026, 11, 16) / 1000
  let store = storage(path)
  t.after(() => {
    store.close()
    rmSync(dir, { recursive: true })
  })
  let service = new Service(store, '', () => now)
  const post = api(req => service.handle(req))
  const { name, salt, proof, device, id } = await register(post, 'Thorn')
  assert.notEqual(service.db.one('SELECT verifier FROM credentials WHERE player=?', id).verifier, proof)
  assert.notEqual(service.db.one('SELECT hash FROM devices WHERE player=?', id).hash, device)
  const friend = await register(post, 'Leaf')
  await post('friend/add', friend.device, { id })
  store.close()
  store = storage(path)
  service = new Service(store, '', () => now + 300)
  assert.equal((await post('profile', device)).id, id)
  assert.equal((await post('friends', device)).pending, 1)
  assert.equal((await post('login', null, { name, salt, proof })).id, id)
  await post('register', null, { name: 'thorn', salt, proof }, 409)
})

test('an empty or stale server list cannot strand a player in matchmaking', async t => {
  const f = await players(t, 3)
  const { post, a, people, tokens, run, clock } = f
  const build = 'test'
  const state = async () => (await post('worlds', a, { build })).servers
  assert.equal(await state(), 0)
  assert.equal((await post('queue', a, { build, kind: 'casual' }, 409)).error, 'offline')
  await post('arena/claim', tokens.arena, { build, run })
  assert.equal(await state(), 2)
  await post('queue', a, { build, kind: 'casual' })
  for (let i = 0; i < 6; ++i) {
    clock.now += 11
    await post('status', a)
  }
  assert.equal((await post('status', a)).phase, 'idle')
  assert.equal(await state(), 0)
  const { host } = await match(f, { finish: false })
  assert.equal(await state(), 1)
  const c = people[2].device
  assert.equal((await post('queue', c, { build, kind: 'ranked' })).servers, 1)
  assert.equal((await post('cancel', c)).phase, 'idle')
  await host('result', { winner: 0, reason: 'defeat' })
  assert.equal(await state(), 2)
})

test('history shows the rating change for the selected season or the whole career', async t => {
  const f = await players(t)
  const { post, a, clock } = f
  await match(f)
  clock.now = Date.UTC(2027, 0, 1) / 1000
  await match(f)
  const current = await post('history', a, { kind: 'arena', season: 20271 })
  const career = await post('history', a, { kind: 'arena', season: 0 })
  assert.equal(current.items.length, 1)
  assert.equal(current.items[0].delta, 24)
  assert.equal(career.items.length, 2)
  assert.equal(career.items.reduce((rating, m) => rating + m.delta, 1000), career.rank.rating)
  assert.notEqual(career.items[0].delta, current.items[0].delta)
})

test('a recovery code identifies one player and resets their password exactly once', async t => {
  const f = await players(t)
  const { db, dispatch, post, a, b, people: [owner] } = f
  const { name, id, salt, proof, code } = owner
  assert.ok(/^[2-9a-hj-np-z]{13}$/.test(code))
  assert.ok(!db.one('SELECT 1 FROM recovery_codes WHERE hash=?', code))
  const second = await post('login', null, { name, salt, proof, remember: 1 })
  for (const reply of [second, await post('profile', a), await post('profile', b, { id }),
    await post('account', null, { name })]) {
    assert.ok(!('code' in reply) && !JSON.stringify(reply).includes(code))
  }
  await match(f)
  const before = await post('profile', a)
  const printed = [code.slice(0, 4), code.slice(4, 9), code.slice(9)].join('-').toUpperCase()
  const lookup = await post('recovery/lookup', null, { code: printed })
  assert.deepEqual(Object.keys(lookup).sort(), ['name', 'ok', 'salt', 'season'])
  assert.equal(lookup.name, name)
  assert.ok(lookup.salt !== salt)
  await post('recovery/reset', null, { code, salt, proof }, 400)
  await post('recovery/reset', null, { code, salt: lookup.salt }, 400)
  await post('profile', a)
  const next = { salt: lookup.salt, proof: randomHex(32) }
  const attempt = () => dispatch(new Request('https://local.invalid/v1/recovery/reset', {
    method: 'POST', headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ code, ...next, id: f.people[1].id })
  }))
  const results = await Promise.all([attempt(), attempt()])
  assert.deepEqual(results.map(r => r.status).sort(), [200, 400])
  const issued = await results.find(r => r.ok).json()
  assert.ok(!issued.device && issued.code !== code && issued.name === name)
  assert.ok(/^[2-9a-hj-np-z]{13}$/.test(issued.code))
  await post('recovery/lookup', null, { code }, 400)
  await post('recovery/reset', null, { code, ...next }, 400)
  await post('profile', a, {}, 401)
  await post('profile', second.device, {}, 401)
  await post('profile', b)
  await post('login', null, { name, salt, proof }, 401)
  const after = await post('login', null, { name, ...next })
  assert.equal(after.id, id)
  assert.equal(after.xp, before.xp)
  assert.deepEqual(after.stats, before.stats)
  assert.equal((await post('recovery/lookup', null, { code: issued.code })).name, name)
})

test('existing accounts can issue a code only with their own session and current password', async t => {
  const { db, post, a, b, people: [owner] } = await players(t)
  db.run('DELETE FROM recovery_codes WHERE player=?', owner.id)
  const credentials = { salt: owner.salt, proof: owner.proof }
  await post('recovery/replace', null, credentials, 401)
  await post('recovery/replace', b, credentials, 401)
  await post('recovery/replace', a, { ...credentials, proof: randomHex(32) }, 401)
  const first = await post('recovery/replace', a, credentials)
  const lookup = await post('recovery/lookup', null, { code: first.code })
  const second = await post('recovery/replace', a, credentials)
  assert.ok(/^[2-9a-hj-np-z]{13}$/.test(second.code))
  await post('recovery/reset', null, { code: first.code, salt: lookup.salt, proof: randomHex(32) }, 400)
  assert.equal((await post('recovery/lookup', null, { code: second.code })).name, owner.name)
  await post('profile', a)
})

test('unknown recovery codes, names and public IDs cannot reset an account and attempts are limited', async t => {
  const { post, clock, people: [owner] } = await players(t)
  for (const code of [null, '', owner.name, owner.id, [], {}, randomHex(16), randomHex(32), 1, ' ']) {
    const reply = await post('recovery/lookup', null, { code }, 400)
    assert.ok(reply.error === 'code' && !reply.name)
  }
  await post('recovery/reset', null, {}, 429)
  clock.now += 60
  assert.equal((await post('recovery/lookup', null, { code: owner.code })).name, owner.name)
})

test('older printed codes still work and rotate to the short format', async t => {
  const { db, post, people: [owner] } = await players(t)
  const code = randomHex(16)
  db.run('UPDATE recovery_codes SET hash=? WHERE player=?', await digest('ek-recovery:' + code), owner.id)
  const printed = code.toUpperCase().match(/.{4}/g).join('-')
  const { name, salt } = await post('recovery/lookup', null, { code: printed })
  assert.equal(name, owner.name)
  const fresh = await post('recovery/reset', null, { code, salt, proof: randomHex(32) })
  assert.ok(/^[2-9a-hj-np-z]{13}$/.test(fresh.code))
  await post('recovery/lookup', null, { code }, 400)
})

test('Social search, presence, chat, lobby consent and blocking across old and new routes', async t => {
  const { post, a, b, people: [alice,bob,third], clock } = await players(t,3)
  const call = (device, data={}, status=200) => post('social',device,data,status)
  const change = (action, other, extra={}) => ({ action, id:other.id, ...extra })
  const find = (s,id) => s.contacts.find(c => c.id===id)
  await call(null,{},401)
  assert.deepEqual((await call(a,{query:'kEePeR'})).results.map(r=>r.name),[bob.name,third.name])
  assert.equal((await call(a,{query:'#'+bob.id.toLowerCase()})).results[0].name,bob.name)
  await call(a,change('send',bob,{text:'Hello'}),404)
  await call(a,change('add',bob))
  const incoming = find(await call(b),alice.id)
  assert.equal(incoming.relation,'incoming')
  await call(b,change('accept',alice))
  assert.equal(find(await call(a),bob.id).online,1)
  const text = 'Hello, "Keeper"! 안녕'
  await call(a,change('send',bob,{text}))
  assert.equal(find(await call(b),alice.id).unread,1)
  assert.equal((await call(b,{thread:alice.id})).messages[0].text,text)
  assert.equal(find(await call(b),alice.id).unread,0)
  assert.deepEqual((await call(third.device,{thread:alice.id})).messages,[])
  await call(a,change('send',bob,{text:'x'.repeat(241)}),400)
  const invite=change('invite',bob,{lobby:'00cafe1100'})
  await call(a,{...invite,lobby:'host:1234'},400)
  await call(b,{action:'toggle',enabled:0})
  await call(a,invite,409)
  await call(b,{action:'toggle',enabled:1})
  await call(a,invite)
  const nonce = find(await call(b),alice.id).nonce
  assert.ok(nonce)
  const accept = change('join',alice,{nonce})
  assert.equal((await call(b,accept)).join,invite.lobby)
  await call(b,accept,404)
  await call(a,invite)
  await call(b,change('decline',alice,{nonce:find(await call(b),alice.id).nonce}))
  assert.ok(!find(await call(b),alice.id).nonce)
  await call(a,invite)
  clock.now+=125
  assert.ok(!find(await call(a),bob.id).online)
  await call(a,invite,409)
  assert.ok(!find(await call(b),alice.id).nonce)
  await call(a,invite)
  const block=await call(b,change('block',alice))
  assert.equal(block.blocks[0].id,alice.id)
  assert.equal(block.contacts.length,0)
  assert.equal((await call(a,{query:bob.name})).results.length,0)
  await post('friend/add',a,{id:bob.id},404)
  await call(a,invite,404)
  await call(a,change('send',bob,{text:'Hello'}),404)
  assert.deepEqual((await call(b,change('unblock',alice))).blocks,[])
  await call(a,change('add',bob))
  await call(b,change('refuse',alice))
  assert.equal((await call(a)).contacts.length,0)
})

test('Social keeps the last 50 messages and clears a thread when a friendship ends', async t => {
  const { post, a, b, people: [alice, bob] } = await players(t)
  const connect = async () => {
    await post('social', a, { action: 'add', id: bob.id })
    await post('social', b, { action: 'accept', id: alice.id })
  }
  await connect()
  for (let i = 0; i < 53; ++i)
    await post('social', a, { action: 'send', id: bob.id, text: 'Turn ' + i })
  const { messages } = await post('social', b, { thread: alice.id })
  assert.equal(messages.length, 50)
  assert.equal(messages[0].text, 'Turn 52')
  assert.equal(messages.at(-1).text, 'Turn 3')
  await post('friend/remove', b, { id: alice.id })
  await connect()
  assert.deepEqual((await post('social', a, { thread: bob.id })).messages, [])
})
