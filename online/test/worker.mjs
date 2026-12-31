// Native workerd test. No sockets or production credentials are needed.
import worker from '../src/index.mjs'
import { League as ProductionLeague } from '../src/index.mjs'
import { smoke, liveGames } from './smoke.mjs'
import { digest, randomHex } from '../src/rules.mjs'
import { Service } from '../src/service.mjs'

// This binding and its fixture method exist only in the workerd test entry.
export class League extends ProductionLeague {
  setHosts(config) {
    this.service = new Service(this.ctx.storage, config)
  }
}

export default {
  async test(controller, env) {
    const testName = crypto.randomUUID()
    const local = { LEAGUE: { getByName: () => env.LEAGUE.getByName(testName) } }
    const dispatch = request => worker.fetch(request, local)
    await smoke(dispatch)
    const tokens = { arena: randomHex(32), world: randomHex(32) }
    const config = []
    for (const [kind, token] of Object.entries(tokens)) {
      config.push({ kind, id: kind, name: kind, host: '127.0.0.1', port: 5678, hash: await digest(token) })
    }
    await env.LEAGUE.getByName(testName).setHosts(JSON.stringify(config))
    await liveGames(dispatch, tokens)
  }
}
