// Rules operate on the coordinator's clock and trusted game reports only.
export const placementCount = 5
export const pageSize = 6
export const maxFriends = 100
export const maxWait = 24
export const hostTTL = 60
export const maxLoad = 180
export const maxGame = 12 * 3600
export const modes = ['ranked', 'casual']

export class Refusal extends Error {
  constructor(code, status = 400) {
    super(code)
    this.status = status
  }
}

export function check(ok, code = 'invalid', status) {
  if (!ok) throw new Refusal(code, status)
}

export function integer(n, max, min = 0) {
  check(Number.isSafeInteger(n) && n >= min && n <= max)
  return n
}

export function field(value, regex) {
  check(typeof value === 'string' && regex.test(value))
  return value
}

export const nameOf = value => field(value, /^[A-Za-z0-9][A-Za-z0-9 _.-]{0,18}$/).trim()
export const playerId = value => field(value, /^[A-F0-9]{8}$/)
export const buildOf = value => field(value, /^[A-Za-z0-9.-]{1,40}$/)
export const slotOf = value => field(value, /^[A-Za-z0-9_-]{1,32}$/)
export const matchId = value => field(value, /^[a-f0-9]{32}$/)
export const ticketOf = value => field(value, /^[a-f0-9]{16}$/)

export function randomHex(bytes) {
  return Array.from(crypto.getRandomValues(new Uint8Array(bytes)),
    b => b.toString(16).padStart(2, '0')).join('')
}

export async function digest(secret) {
  const bytes = new Uint8Array(await crypto.subtle.digest('SHA-256', new TextEncoder().encode(secret)))
  return Array.from(bytes, b => b.toString(16).padStart(2, '0')).join('')
}

// Calendar quarters in UTC. Zero is reserved for the separate career standings.
export function seasonAt(t) {
  const date = new Date(t * 1000)
  return date.getUTCFullYear() * 10 + 1 + Math.floor(date.getUTCMonth() / 3)
}

export function seasonOf(n, current) {
  if (n === undefined) return current
  check(n === 0 || (integer(n, current, 20261) && n % 10 >= 1 && n % 10 <= 4))
  return n
}

export function tier(row) {
  if (!row || row.placements < placementCount) return 0
  return Math.max(1, Math.min(7, Math.floor(row.rating / 200) - 2))
}

export function level(xp) {
  return 1 + Math.floor(Math.sqrt(xp / 100))
}

// Frame and title have independent selections. The highest completed-season
// tier unlocks a permanent second set, even after the ladder resets.
export function rewards(xp, best) {
  const lv = level(xp)
  return { level: lv, next: lv * lv * 100, best,
    unlocks: [1, 2, 5, 10].filter(n => n <= lv).length - 1 }
}

export function canEquip(choice, { unlocks, best }) {
  integer(choice, 10)
  return choice <= unlocks || (choice >= 4 && choice <= best + 3)
}

export function elo(a, b, score) {
  // Symmetric, zero-sum, including when a rating hits a boundary.
  const k = Math.min(a.placements, b.placements) < placementCount ? 48 : 32
  const delta = Math.round(k * (score - 1 / (1 + 10 ** ((b.rating - a.rating) / 400))))
  return Math.max(-a.rating, b.rating - 4000, Math.min(delta, b.rating, 4000 - a.rating))
}

// The only accepted image format is the cropped portion of PlayerCard v1.
// The owner ID, date, slot, statistics and original file are never uploaded.
export function portraitOf(s) {
  if (s === '') return s
  check(typeof s === 'string' && s.length <= 65668)
  let raw
  try { raw = atob(s) } catch { throw new Refusal('invalid') }
  const bytes = Uint8Array.from(raw, c => c.charCodeAt(0))
  const [frames, side] = bytes
  check(frames > 0 && frames <= 24 && side > 0 && side <= 112 &&
    side * side * frames <= 24576 && bytes.length === 98 + 2 * frames * side * side)
  const view = new DataView(bytes.buffer)
  for (let i = 0; i < 24; ++i) {
    const ms = view.getUint32(2 + 4 * i, true)
    check(i >= frames ? ms === 0 : (ms <= 15000000 && (frames === 1 || ms >= 20)))
  }
  for (let i = 0; i < frames * side * side; ++i) {
    const px = view.getUint16(98 + 2 * i, true)
    if (!px) continue
    const dx = 2 * (i % side) + 1 - side
    const dy = 2 * (Math.floor(i / side) % side) + 1 - side
    check(px >= 32768 && dx * dx + dy * dy <= side * side)
  }
  return btoa(raw)
}
