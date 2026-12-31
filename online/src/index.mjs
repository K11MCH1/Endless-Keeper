import { DurableObject } from 'cloudflare:workers'
import { Service } from './service.mjs'

export class League extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env)
    this.service = new Service(ctx.storage, env.EK_SERVERS)
  }
  fetch(request) { return this.service.handle(request) }
}

export default {
  fetch(request, env) {
    return env.LEAGUE.getByName('global-v1').fetch(request)
  }
}
