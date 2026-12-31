// The account is always derived from the authenticated device. A lobby invite
// names a public Deathmatch session, never a client-provided network address.
import { check, field, integer, maxFriends, playerId, randomHex } from './rules.mjs'
import { blocked, friends, friendship } from './profiles.mjs'

const active = `EXISTS (SELECT 1 FROM devices d JOIN social_live l ON l.device=d.hash
  WHERE d.player=p.id AND l.seen>? AND d.expires>?)`
const columns = `p.id,p.name,coalesce((SELECT rowid FROM pictures WHERE player=p.id),0) AS portrait`
const enabled = 'coalesce((SELECT invites FROM social_options WHERE player=p.id),1)'
const visible = `p.id<>? AND NOT EXISTS (SELECT 1 FROM blocks WHERE
  (owner=? AND target=p.id) OR (owner=p.id AND target=?))`

function search(db, player, query, contacts) {
  check(typeof query === 'string' && query.length <= 20)
  const text = query.trim()
  if (!text) return []
  const id = text.replace(/^#/, '').toUpperCase()
  const exact = /^[0-9A-F]{8}$/.test(id)
  const rows = db.all(`SELECT ${columns} FROM players p WHERE ${visible} AND
    (${exact ? 'p.id=? OR p.name=?' : 'instr(lower(p.name),lower(?))>0'})
    ORDER BY (p.id=?) DESC,(p.name=?) DESC,p.name LIMIT 100`,
    player, player, player, ...(exact ? [id,text] : [text]), id,text)
  const relations = new Map(contacts.map(contact => [contact.id, contact.relation]))
  return rows.map(row => ({ ...row, relation: relations.get(row.id) ?? 'none' }))
}

function change(ctx, player, data) {
  const { db, now } = ctx
  const op = data.action
  if (!op || op === 'sync') return {}
  if (op === 'toggle') {
    db.run('INSERT OR REPLACE INTO social_options VALUES(?,?)',player,integer(data.enabled,1))
    if (!data.enabled) db.run('DELETE FROM invitations WHERE recipient=?',player)
    return {}
  }
  const id = playerId(data.id)
  check(player !== id)
  if (op === 'unblock') {
    db.run('DELETE FROM blocks WHERE owner=? AND target=?',player,id)
    return {}
  }
  const [a,b] = [player,id].sort()
  if (op === 'block') {
    check(db.one('SELECT 1 FROM players WHERE id=?',id), 'missing',404)
    check(db.one('SELECT count(*) AS n FROM blocks WHERE owner=?',player).n < maxFriends, 'full',409)
    db.run('INSERT OR IGNORE INTO blocks VALUES(?,?)', player,id)
    db.run('DELETE FROM friends WHERE a=? AND b=?',a,b)
    db.run('DELETE FROM invitations WHERE (sender=? AND recipient=?) OR (sender=? AND recipient=?)',a,b,b,a)
    db.run('DELETE FROM messages WHERE a=? AND b=?',a,b)
    return {}
  }
  check(!blocked(db,player,id), 'missing',404)
  if (['add','accept','remove','refuse'].includes(op)) {
    if (op === 'refuse') check(friendship(db,player,id) === 'incoming', 'missing',404)
    friends(ctx,'friend/' + (op === 'refuse' ? 'remove' : op),player,{id})
    return {}
  }
  if (op === 'portrait') {
    const row = db.one('SELECT picture,rowid AS revision FROM pictures WHERE player=?',id)
    return { portraitId: id, revision: row?.revision ?? 0, picture: row?.picture ?? '' }
  }
  check(friendship(db,player,id) === 'friends','missing',404)
  if (op === 'invite') {
    const lobby = field(data.lobby,/^[a-f0-9]{10}$/)
    check(db.one(`SELECT 1 FROM players p WHERE p.id=? AND ${active} AND ${enabled}`,id,now-30,now),'offline',409)
    // A new invitation cannot replace an unanswered one and generate another toast.
    db.run('INSERT OR IGNORE INTO invitations VALUES(?,?,?,?,?)',player,id,lobby,randomHex(8),now+120)
  } else if (op === 'join' || op === 'decline') {
    const invite = db.one('SELECT lobby FROM invitations WHERE sender=? AND recipient=? AND nonce=? AND expires>?',
      id,player,field(data.nonce,/^[a-f0-9]{16}$/),now)
    check(invite,'missing',404)
    db.run('DELETE FROM invitations WHERE sender=? AND recipient=?',id,player)
    if (op === 'join') return { join: invite.lobby }
  } else if (op === 'send') {
    const text = data.text
    check(typeof text === 'string' && text.trim() && !/[\x00-\x1f\x7f-\x9f\u2028\u2029\u202a-\u202e\u2066-\u2069\ud800-\udfff]/u.test(text)
      && new TextEncoder().encode(text).length <= 240)
    db.run('INSERT INTO messages(a,b,sender,text,sent,unread) VALUES(?,?,?,?,?,1)',a,b,player,text.trim(),now)
    db.run(`DELETE FROM messages WHERE a=? AND b=? AND seq IN
      (SELECT seq FROM messages WHERE a=? AND b=? ORDER BY seq DESC LIMIT -1 OFFSET 50)`,a,b,a,b)
  } else check(false)
  return {}
}

export function social(ctx, player, device, data) {
  const { db, now } = ctx
  db.run('DELETE FROM social_live WHERE seen<=?',now-30)
  db.run('INSERT OR REPLACE INTO social_live VALUES(?,?)',device,now)
  db.run('DELETE FROM invitations WHERE expires<=?',now)
  const extra = change(ctx,player,data)
  if (data.action === 'portrait') return extra
  const thread = data.thread && playerId(data.thread)
  let messages = []
  if (thread && friendship(db,player,thread) === 'friends' && !blocked(db,player,thread)) {
    const [a,b] = [player,thread].sort()
    db.run('UPDATE messages SET unread=0 WHERE a=? AND b=? AND sender=? AND unread=1',a,b,thread)
    messages = db.all('SELECT text,sent,(sender=?) AS mine FROM messages WHERE a=? AND b=? ORDER BY seq DESC LIMIT 50',player,a,b)
  }
  const contacts = db.all(`SELECT ${columns},${active} AS online,${enabled} AS invites,
    CASE WHEN f.sender='' THEN 'friends' WHEN f.sender=? THEN 'sent' ELSE 'incoming' END AS relation,
    i.nonce,m.seq,m.text AS preview,(m.unread AND m.sender=p.id) AS unread
    FROM friends f JOIN players p ON p.id=CASE WHEN f.a=? THEN f.b ELSE f.a END
    LEFT JOIN invitations i ON i.sender=p.id AND i.recipient=?
    LEFT JOIN messages m ON m.seq=(SELECT seq FROM messages WHERE a=f.a AND b=f.b ORDER BY seq DESC LIMIT 1)
    WHERE f.a=? OR f.b=? ORDER BY (i.nonce IS NOT NULL) DESC,(relation='incoming') DESC,
    (relation='sent'),online DESC,p.name LIMIT ?`,now-30,now,player,player,player,player,player,maxFriends)
  const blocks = db.all('SELECT p.id,p.name FROM blocks b JOIN players p ON p.id=b.target WHERE b.owner=? ORDER BY p.name',player)
  const self = db.one(`SELECT p.id,p.name,${enabled} AS invites FROM players p WHERE p.id=?`,player)
  return { ...extra, ...self, contacts, blocks, thread:thread || '', messages,
    query:data.query ?? '', results:search(db,player,data.query ?? '',contacts) }
}
