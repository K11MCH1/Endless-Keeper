// Local, in-memory adapter for node --test. Never used by the live Worker.
import { DatabaseSync } from 'node:sqlite'
import { timingSafeEqual } from 'node:crypto'
import { Service } from '../src/service.mjs'
import { randomHex, digest } from '../src/rules.mjs'
import { api } from './smoke.mjs'

// Cloudflare exposes this primitive on SubtleCrypto. Use the Node equivalent here.
crypto.subtle.timingSafeEqual ??= timingSafeEqual

export function storage(path = ':memory:') {
  const db = new DatabaseSync(path)
  return {
    sql: {
      exec(query, ...params) {
        if (query.trim().startsWith('CREATE TABLE')) {
          db.exec(query)
          return []
        }
        return db.prepare(query).all(...params)
      }
    },
    transactionSync(fn) {
      db.exec('BEGIN IMMEDIATE')
      try {
        const result = fn()
        db.exec('COMMIT')
        return result
      } catch (error) {
        db.exec('ROLLBACK')
        throw error
      }
    },
    close() { db.close() }
  }
}

export async function fixture(t) {
  const tokens = {}
  const hosts = []
  for (const kind of ['arena', 'world', 'backup']) {
    const token = tokens[kind] = randomHex(32)
    hosts.push({ id: kind, name: 'Test ' + kind, kind: kind === 'world' ? 'world' : 'arena',
      host: '127.0.0.1', port: 5570 + hosts.length, hash: await digest(token) })
  }
  const clock = { now: Date.UTC(2026, 11, 31, 23, 30) / 1000 }
  const store = storage()
  t.after(() => store.close())
  const service = new Service(store, JSON.stringify(hosts), () => clock.now)
  const dispatch = r => service.handle(r)
  const post = api(dispatch)
  const run = randomHex(16)
  return { tokens, clock, db: service.db, dispatch, post, run }
}
