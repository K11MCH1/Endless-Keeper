import { randomHex } from '../src/rules.mjs'

export async function register(post, name) {
  const { exists, salt, recovery, social } = await post('account', null, { name })
  expect(recovery === 1, 'account recovery available')
  expect(social === 1, 'social service available')
  expect(!exists && salt.length === 32, 'unused name with unique salt')
  const proof = randomHex(32)
  const result = await post('register', null, { name, salt, proof })
  return { ...result, proof, salt }
}

export function api(fetch) {
  return async (op, token, data = {}, expected = 200) => {
    const headers = { 'Content-Type': 'application/json' }
    if (token) headers.Authorization = 'Bearer ' + token
    const res = await fetch(new Request('https://local.invalid/v1/' + op,
      { method: 'POST', headers, body: JSON.stringify(data) }))
    const body = await res.json()
    if (res.status !== expected || body.ok !== +(expected === 200) || !res.headers.get('Cache-Control')?.includes('no-store')) {
      throw new Error(op + ' expected ' + expected + ', got ' + res.status + ' ' + (body.error ?? ''))
    }
    return body
  }
}

export function expect(condition, what) {
  if (!condition) throw new Error(what)
}

export async function smoke(fetch) {
  const post = api(fetch)
  const a = await register(post, 'Aster')
  const b = await register(post, 'Birch')
  expect(a.id !== b.id && a.device.length === 64 && a.level === 1, 'distinct players')
  const p = await post('profile', b.device, { id: a.id })
  expect(!p.device && !p.devices && p.name === 'Aster' && p.relation === 'none', 'private device data')
  await post('arena/claim', a.device, {}, 403)
  await post('arena/result', a.device, { winner: 0 }, 403)
  await post('world/sync', a.device, {}, 403)
  await post('edit', a.device, { xp: 1000, rating: 2700, placements: 50 })
  expect((await post('board', b.device, { metric: 'rating' })).items.length === 0, 'private results excluded')
  await post('edit', a.device, { frame: 1 }, 403)
  await post('friend/add', a.device, { id: b.id })
  expect((await post('friends', b.device)).items[0].relation === 'incoming', 'incoming request')
  await post('friend/accept', b.device, { id: a.id })
  await post('social', a.device, { action: 'send', id: b.id, text: 'Hello Birch' })
  const thread = await post('social', b.device, { thread: a.id, query: 'ast' })
  expect(thread.messages[0].text === 'Hello Birch' && thread.results[0].id === a.id, 'social thread and search')
  await post('social', b.device, { action: 'block', id: a.id })
  await post('social', a.device, { action: 'send', id: b.id, text: 'Blocked' }, 404)
  const login = { name: 'aSTer', salt: a.salt, proof: a.proof, remember: 1 }
  expect((await post('account', null, login)).exists === 1, 'case-insensitive name')
  await post('register', null, login, 409)
  await post('login', null, { ...login, proof: randomHex(32) }, 401)
  const second = await post('login', null, login)
  expect(!second.code && !p.code && !!a.code, 'code appears only when issued')
  const { name, salt } = await post('recovery/lookup', null, { code: b.code })
  expect(name === b.name && salt !== b.salt, 'find username')
  const proof = randomHex(32)
  const reset = await post('recovery/reset', null, { code: b.code, proof, salt })
  expect(reset.code && reset.code !== b.code && !reset.device, 'new code without login')
  await post('recovery/lookup', null, { code: b.code }, 400)
  await post('profile', b.device, {}, 401)
  const recovered = await post('login', null, { name, proof, salt })
  expect(recovered.id === b.id, 'same profile after reset')
  expect(second.id === a.id && second.devices === 2 && second.xp === 0, 'same account')
  await post('revoke', second.device)
  await post('profile', a.device, {}, 401)
  expect((await post('worlds', second.device, { build: 'test' })).servers === 0, 'no hosts')
  await post('queue', second.device, { kind: 'ranked', build: 'test' }, 409)
}

export async function liveGames(fetch, hosts) {
  const post = api(fetch)
  const [a, b] = await Promise.all(['Aspen', 'Berry'].map(name => register(post, name)))
  const build = 'local-1', run = crypto.randomUUID().replaceAll('-', '')
  await post('arena/claim', hosts.arena, { build, run })
  await post('queue', a.device, { build, kind: 'ranked' })
  expect((await post('status', a.device)).phase === 'queued', 'queued')
  expect((await post('cancel', a.device)).phase === 'idle', 'cancelled')
  for (const p of [a, b]) await post('queue', p.device, { build, kind: 'ranked' })
  const game = await post('arena/claim', hosts.arena, { build, run })
  expect(game.seats.length === 2 && game.seats[0].player === a.id, 'two real seats')
  const action = { id: game.id, run }
  await post('arena/ready', hosts.arena, action)
  await post('arena/start', hosts.arena, action)
  const result = { ...action, winner: 0, reason: 'defeat' }
  await Promise.all([1, 2].map(() => post('arena/result', hosts.arena, result)))
  expect((await post('profile', a.device)).stats.wins === 1, 'transactional result')
  const sync = data => post('world/sync', hosts.world, { build, run, free: 2, accepted: [], samples: [], ...data })
  await sync({ serial: 1 })
  await post('world/join', a.device, { build, host: 'world' })
  const { seats } = await sync({ serial: 2 })
  const ticket = seats[0].ticket
  const sample = { ticket, world: '0123456789abcdef', seat: 0, played: 100, day: 25, keepers: 30, heroes: 30, creatures: 100, gold: 2000 }
  await sync({ serial: 3, accepted: [ticket], samples: [sample] })
  await sync({ serial: 4, samples: [{ ...sample, keepers: 32 }] })
  expect((await post('board', a.device, { metric: 'keepers' })).items[0].score === 2, 'world baseline')
}
