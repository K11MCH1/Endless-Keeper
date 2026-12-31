'use strict';
// Keeper Recomped launcher page. Java side: window.KR (LauncherActivity.Bridge);
// Java calls back through kr.onEvent(type, data).

const $ = (id) => document.getElementById(id);
const bridge = window.KR || null;

// Only remember authored page text, before any player, file or website data arrives.
// The credits and folder hint include bold text. Translate each as a whole sentence.
const originalText = [];
for (const node of document.querySelectorAll('p, h2, h3, button, .lbl, small, dt, dd, label, .tabs span, #progressLabel, .links a')) {
  if (node.tagName === 'P' && node.querySelector('b') && !node.querySelector('a')) {
    const content = Array.from(node.childNodes);
    originalText.push([node.textContent.trim(), value => {
      if (value) node.textContent = value;
      else node.replaceChildren(...content);
    }]);
  } else {
    for (const child of node.childNodes) {
      if (child.nodeType !== Node.TEXT_NODE || !child.data.trim()) continue;
      const original = child.data;
      originalText.push([original.trim(), value => { child.data = value || original; }]);
    }
  }
}

let strings = {};
let language = '';
const tr = key => Object.hasOwn(strings, key) ? strings[key] : key;
const htmlText = key => esc(tr(key));

function statusText(text, args) {
  if (!text) return '';
  if (args?.length) {
    let i = 0;
    return tr(text).replace(/%s/g, () => args[i++]);
  }
  if (Object.hasOwn(strings, text)) return tr(text);
  const split = text.indexOf(': ');
  return split > 0 ? tr(text.slice(0, split)) + ': ' + tr(text.slice(split + 2)) : text;
}

function applyLanguage(schema) {
  const selected = schema.settings.find(d => d.key === 'language')?.value || 'ENG';
  if (selected === language) return;
  $('toast').classList.add('hidden');
  strings = schema.strings || {};
  language = selected;
  document.documentElement.lang = strings['@lang'] || 'en';
  for (const [source, set] of originalText) set(Object.hasOwn(strings, source) ? strings[source] : null);
  kr.loaded = {};
  // Keep any fetched builds and the player's pending selection when relabelling.
  for (const option of $('ekBuild').options) {
    if (option.value === 'builtin') option.text = (kr.st?.app_version || tr('App')) + ' · ' + tr('Bundled');
    if (option.value === 'local') option.text = kr.st.local_engine + ' · ' + tr('Local');
  }
  if (branchMessage) showBranchMessage(branchMessage, branchError);
  if (kr.progress.running || kr.progress.result) paintProgress(kr.progress);
  if (kr.updateData) kr.onUpdate(kr.updateData);
  if (kr.st) {
    $('versionList').classList.add('hidden');
    if (kr.activeTab === 'news') loadNews();
    if (kr.activeTab === 'workshop') loadWorkshop();
  }
}

const kr = {
  st: null,
  progress: { running: false },
  seq: 0,
  pending: {},
  loaded: {},
  activeTab: 'play',

  onEvent(type, data) {
    if (type === 'progress') this.onProgress(data);
    else if (type === 'state') this.applyState(data);
    else if (type === 'resume') { renderForms(); this.applyState(data); }
    else if (type === 'update') this.onUpdate(data);
    else if (type === 'toast') toast(data.message, data.args);
    else if (type === 'api') {
      const cb = this.pending[data.id];
      delete this.pending[data.id];
      if (cb) data.ok ? cb.resolve(data.body) : cb.reject(new Error(data.error || 'failed'));
    }
  },

  // Back gesture: close the sheet, else return to Play, else let Android close the app.
  back() {
    if (!$('modal').classList.contains('hidden')) { closeModal(); return true; }
    if (this.activeTab !== 'play') { showTab('play'); return true; }
    return false;
  },

  api(endpoint) {
    return this.call((id) => bridge.api(endpoint, id));
  },

  // Async bridge call answered by an "api" event carrying the same id.
  call(start) {
    return new Promise((resolve, reject) => {
      if (!bridge) return reject(new Error('offline preview'));
      const id = 'r' + (++this.seq);
      this.pending[id] = { resolve, reject };
      start(id);
    });
  },

  refresh() {
    if (!bridge) return;
    try { this.applyState(JSON.parse(bridge.state())); } catch (e) { console.log('state: ' + e); }
  },

  applyState(s) {
    this.st = s;
    const state = s.state || {};
    $('appVersion').textContent = s.app_version ? 'v' + s.app_version : '';
    $('folderPath').textContent = s.folder || (state.source_path ? tr('Imported') + ': ' + state.source_path : tr('No folder chosen'));

    const facts = [];
    const fact = (k, v, cls) => facts.push(`<dt>${htmlText(k)}</dt><dd class="${cls || ''}">${esc(v)}</dd>`);
    if (state.imported_at) fact('Imported', (state.kfx_from_folder ? 'KeeperFX ' : 'Dungeon Keeper ') + (state.source_files || '') + ' ' + tr('files'));
    const kv = state.kfx_version;
    // Prepare & Build installs the newest alpha too, not only Update.
    if (this.updateVersion && state.alpha_version === this.updateVersion) $('updateBanner').classList.add('hidden');
    fact('KeeperFX', kv ? (kv === 'folder' ? tr('from your folder') : kv) + (state.alpha_version ? ' + alpha ' + state.alpha_version : '') : tr('not installed'), kv ? 'ok' : '');
    if (state.last_error) fact('Last error', statusText(state.last_error), 'bad');
    $('facts').innerHTML = facts.join('');

    const running = s.running || this.progress.running;
    const ready = s.kfx_ready && state.prepared;

    refreshBranchControls(s, running || !ready);
    const engine = (s.version || {}).engine;
    const ei = s.engine_info || {};
    const vf = [];
    vf.push(`<dt>${htmlText('Game data')}</dt><dd>${esc(ready ? 'KeeperFX ' + (kv && kv !== 'folder' ? kv : tr('from your folder'))
      + (s.selected_build ? ' + Endless Keeper ' + s.selected_build : '') : tr('not installed'))}</dd>`);
    vf.push(`<dt>${htmlText('Engine')}</dt><dd class="${s.engine ? 'ok' : 'bad'}">${esc(s.engine
      ? engine || ('Endless Keeper ' + (s.app_version || '') + (ei.version ? ' (KeeperFX ' + ei.version + ')' : '') + ', ' + tr('built into the app'))
      : tr('not in this build'))}</dd>`);
    $('versionFacts').innerHTML = vf.join('');
    $('versionWarn').textContent = '';
    $('versionWarn').classList.add('hidden');
    $('rebuild').classList.add('hidden');
    $('changeVersion').classList.add('hidden');
    $('playKfx').disabled = running || !ready || !s.engine;
    $('playOriginal').disabled = running || !ready || !s.engine;
    $('originalCaption').textContent = tr('Original campaign only, no mods, own saves — on the KeeperFX engine');
    $('kfxCaption').textContent = ready
      ? 'KeeperFX ' + (kv === 'folder' ? '' : kv || '') + (state.alpha_version ? ' alpha ' + state.alpha_version : '') + ' · ' + tr('campaigns, mods, multiplayer')
      : tr('Prepare the game first');
    if (!this.progress.running && !state.prepared && !this.progress.result) {
      setProgress(0, s.folder || state.imported_at ? 'Ready to prepare' : 'Choose your game folder', '');
    } else if (!this.progress.running && state.prepared && !this.progress.result) {
      setProgress(100, tr('Prepared') + ' ' + (state.prepared_at || '').slice(0, 10), '');
    }
    $('prepare').textContent = tr(running ? 'Cancel' : (state.prepared ? 'Prepare & Build again' : 'Prepare & Build'));
    $('prepare').classList.toggle('danger', !!running);
    $('pickFolder').disabled = !!running;

    const dev = [];
    if (s.device) dev.push(`<dt>${htmlText('Device')}</dt><dd>${esc(s.device)}</dd>`);
    if (s.display) dev.push(`<dt>${htmlText('Display')}</dt><dd>${esc(s.display)}</dd>`);
    $('deviceFacts').innerHTML = dev.join('');
    $('savesDir').textContent = s.saves_dir ? s.saves_dir + (s.saves_access ? '' : ' (' + tr('All files access is off') + ')') : tr('Inside the app');
    $('appSaves').disabled = !s.saves_dir;
  },

  onProgress(p) {
    this.progress = p;
    paintProgress(p);
    if (p.result === 'ok' && !p.running) {
      if (p.task === 'kfx_import' || p.task === 'kfx_export') toast(p.label, p.labelArgs);
      if (p.task === 'workshop') { toast(p.label || 'Installed', p.labelArgs); this.loaded.workshop = false; if (this.activeTab === 'workshop') loadWorkshop(); }
      if (p.task === 'update') $('updateBanner').classList.add('hidden');
      if (p.task === 'version') { $('versionList').classList.add('hidden'); toast('Version installed. Rebuild the game for its engine.'); }
      if (p.task === 'build') toast('Engine built for this version.');
    }
    if (!p.running) this.refresh();
    else if (this.st && !this.st.running) { this.st.running = true; this.applyState(this.st); }
  },

  onUpdate(u) {
    this.updateData = u;
    this.updateVersion = u.version.replace(/^Alpha patch /, '');
    if (this.st && (this.st.state || {}).alpha_version === this.updateVersion) return;
    $('updateText').textContent = u.version + ' ' + tr('is available') + (u.title ? ' — ' + u.title : '');
    $('updateBanner').classList.remove('hidden');
  },
};
window.kr = kr;

function esc(s) {
  return String(s == null ? '' : s).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
}

function paintProgress(p) {
  const box = $('progressBox');
  box.classList.toggle('running', !!p.running);
  box.classList.toggle('error', p.result === 'error');
  if (p.running) {
    setProgress(p.percent || 0, p.label || 'Working', p.detail || '', p.labelArgs, p.detailArgs);
  } else if (p.result === 'error') {
    setProgress(p.percent || 0, 'Failed', p.error || '');
  } else if (p.result === 'cancelled') {
    setProgress(p.percent || 0, 'Cancelled', '');
  } else if (p.result === 'ok') {
    const own = p.task === 'workshop' || p.task === 'kfx_import' || p.task === 'kfx_export';
    setProgress(100, own ? p.label : 'Ready to play', '', own ? p.labelArgs : null);
  }
}

function setProgress(pct, label, detail, labelArgs, detailArgs) {
  $('progressFill').style.width = Math.max(0, Math.min(100, pct)) + '%';
  $('progressLabel').textContent = statusText(label, labelArgs);
  $('progressPct').textContent = pct > 0 && pct < 100 ? pct + '%' : '';
  $('progressDetail').textContent = statusText(detail, detailArgs);
}

let toastTimer = 0;
function toast(msg, args) {
  if (!msg) return;
  const t = $('toast');
  t.textContent = statusText(msg, args);
  t.classList.remove('hidden');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => t.classList.add('hidden'), 3800);
}

function openModal(title, text) {
  $('modalTitle').textContent = title;
  $('modalBody').textContent = text;
  $('modal').classList.remove('hidden');
}
function closeModal() { $('modal').classList.add('hidden'); }

// Only formatting tags from keeperfx.net articles; links open in the browser.
function safeHtml(html) {
  const doc = new DOMParser().parseFromString('<div>' + (html || '') + '</div>', 'text/html');
  const allowed = new Set(['P', 'B', 'STRONG', 'I', 'EM', 'UL', 'OL', 'LI', 'A', 'BR', 'CODE', 'H1', 'H2', 'H3', 'H4', 'BLOCKQUOTE', 'DIV', 'SPAN']);
  const walk = (node) => {
    for (const child of Array.from(node.children)) {
      if (!allowed.has(child.tagName)) { child.replaceWith(document.createTextNode(child.textContent)); continue; }
      for (const attr of Array.from(child.attributes)) {
        if (!(child.tagName === 'A' && attr.name === 'href')) child.removeAttribute(attr.name);
      }
      if (child.tagName === 'A') {
        const href = child.getAttribute('href') || '';
        child.removeAttribute('href');
        if (/^https?:\/\//.test(href)) child.setAttribute('data-href', href);
      }
      walk(child);
    }
  };
  const root = doc.body.firstChild;
  walk(root);
  return root.innerHTML;
}

document.addEventListener('error', (e) => {
  if (e.target && e.target.tagName === 'IMG') e.target.remove();
}, true);

// ---- tabs ----
function showTab(name) {
  kr.activeTab = name;
  document.querySelectorAll('.tab').forEach((t) => t.classList.toggle('active', t.id === 'tab-' + name));
  document.querySelectorAll('#tabs button').forEach((b) => b.classList.toggle('active', b.dataset.tab === name));
  $('main').scrollTop = 0;
  if (name === 'workshop' && !kr.loaded.workshop) loadWorkshop();
  if (name === 'news' && !kr.loaded.news) loadNews();
  if (name === 'credits' && !kr.loaded.credits) loadLicenses();
}

function websiteOff(list) {
  if (kr.st && kr.st.website === false) {
    list.innerHTML = `<p class="empty">${htmlText('Website integration is off (Advanced → Launcher).')}</p>`;
    return true;
  }
  return false;
}

async function loadNews() {
  const list = $('newsList');
  if (websiteOff(list)) return;
  list.innerHTML = `<p class="empty">${htmlText('Loading…')}</p>`;
  try {
    const body = await kr.api('news/latest');
    kr.loaded.news = true;
    const items = body.articles || [];
    if (!items.length) { list.innerHTML = `<p class="empty">${htmlText('No news.')}</p>`; return; }
    list.innerHTML = (body._offline ? `<p class="hint">${htmlText('Offline — showing saved news.')}</p>` : '') + items.map((a) => `
      <article class="item news">
        ${a.image ? `<img loading="lazy" src="${esc(a.image)}" alt="">` : ''}
        <div class="body">
          <h4>${esc(a.title)}</h4>
          <div class="meta">${esc(a.created_timestamp || '')}</div>
          <div class="text">${safeHtml(a.excerpt_html || esc(a.excerpt || ''))}</div>
          <div class="actions"><button class="btn small" data-href="${esc(a.url || 'https://keeperfx.net')}">${htmlText('Read on keeperfx.net')}</button></div>
        </div>
      </article>`).join('');
  } catch (e) {
    list.innerHTML = `<p class="empty">${htmlText('Could not load news')}: ${esc(statusText(e.message))}</p>`;
  }
}

function workshopId(url) {
  const m = /\/workshop\/item\/(\d+)/.exec(url || '');
  return m ? m[1] : null;
}

async function loadWorkshop() {
  const list = $('workshopList');
  if (websiteOff(list)) return;
  list.innerHTML = `<p class="empty">${htmlText('Loading…')}</p>`;
  try {
    const body = await kr.api('workshop/latest');
    kr.loaded.workshop = true;
    const installed = (kr.st && kr.st.state && kr.st.state.workshop) || {};
    const items = body.workshop_items || [];
    if (!items.length) { list.innerHTML = `<p class="empty">${htmlText('No workshop items.')}</p>`; return; }
    list.innerHTML = (body._offline ? `<p class="hint">${htmlText('Offline — showing saved items.')}</p>` : '') + items.map((w) => {
      const id = workshopId(w.url);
      const by = w.submitter && w.submitter.username ? ' · ' + w.submitter.username : '';
      return `
      <article class="item">
        ${w.thumbnail || w.image ? `<img loading="lazy" src="${esc(w.thumbnail || w.image)}" alt="">` : ''}
        <div class="body">
          <h4>${esc(w.name)}</h4>
          <div class="meta">${esc(w.category || '')}${esc(by)} · ${esc(w.created_timestamp || '')}
            ${id && installed[id] ? ` <span class="badge">${htmlText('Installed')}</span>` : ''}</div>
          <div class="text">${esc(w.description || '')}</div>
          <div class="actions">
            ${id ? `<button class="btn small" data-install="${esc(id)}" data-name="${esc(w.name)}" data-url="${esc(w.url)}">${installed[id] ? htmlText('Reinstall') : htmlText('Install')}</button>` : ''}
            <button class="btn small" data-href="${esc(w.url)}">${htmlText('Details')}</button>
          </div>
        </div>
      </article>`;
    }).join('');
  } catch (e) {
    list.innerHTML = `<p class="empty">${htmlText('Could not load the workshop')}: ${esc(statusText(e.message))}</p>`;
  }
}

async function installWorkshop(id, name, pageUrl) {
  if (!kr.st || !kr.st.kfx_ready) { toast('Prepare KeeperFX first (Play tab).'); return; }
  try {
    const body = await kr.call((cb) => bridge.workshopFiles(id, pageUrl, cb));
    const files = (body.files || []).filter((f) => /\.(zip|7z)$/i.test(f.filename || ''));
    if (!files.length) {
      toast('No direct download for this item — opening keeperfx.net.');
      bridge && bridge.open(pageUrl);
      return;
    }
    const f = files[0];
    const err = bridge.installWorkshop(id, name, f.url, f.filename, String(f.size || -1));
    if (err) toast(err); else { toast(tr('Installing') + ' ' + name + '…'); showTab('play'); }
  } catch (e) {
    toast(tr('Install failed') + ': ' + statusText(e.message));
  }
}

function loadLicenses() {
  kr.loaded.credits = true;
  let names = [];
  try { names = JSON.parse(bridge ? bridge.licenses() : '[]'); } catch (e) { names = []; }
  // compiler/<package>-files/share/doc/<name>/<FILE> → "<package> · <FILE>"; native/dependency-x.txt → "x"
  const label = (n) => {
    const m = n.match(/^compiler\/([^/]+)-files\/.*\/([^/]+)$/);
    if (m) return m[1] + ' · ' + m[2].replace(/\.txt$/i, '');
    return n.replace(/^native\//, '').replace(/^dependency-/, '').replace(/(\.txt)+$/i, '');
  };
  $('licenseList').innerHTML = names.length
    ? names.map((n) => `<button class="btn small" data-license="${esc(n)}">${esc(label(n))}</button>`).join('')
    : `<p class="hint">${htmlText('No licence files in this build.')}</p>`;
}

// ---- settings forms ----
function renderForms() {
  let schema = { settings: [] };
  try { schema = JSON.parse(bridge ? bridge.schema() : '{"settings":[]}'); } catch (e) { console.log('schema: ' + e); }
  applyLanguage(schema);
  const byTab = {};
  for (const d of schema.settings) {
    (byTab[d.tab] = byTab[d.tab] || {});
    (byTab[d.tab][d.section] = byTab[d.tab][d.section] || []).push(d);
  }
  document.querySelectorAll('[data-form]').forEach((form) => {
    const sections = byTab[form.dataset.form] || {};
    form.innerHTML = Object.keys(sections).map((sec) => `
      <h3>${htmlText(sec)}</h3>
      <div class="card">${sections[sec].map(field).join('')}</div>`).join('');
  });
  // Play → Game version shows Advanced → "Keep downloaded archives" reversed.
  const keep = schema.settings.find((d) => d.key === 'keep_downloads');
  $('deletePatches').checked = !keep || keep.value !== '1';
}

$('deletePatches').onchange = () => {
  const err = bridge ? bridge.set('keep_downloads', $('deletePatches').checked ? '0' : '1') : '';
  if (err) toast(err);
  renderForms();
};

function field(d) {
  const help = d.help ? `<small>${htmlText(d.help)}</small>` : '';
  let control = '';
  if (d.type === 'bool') {
    control = `<label class="switch"><input type="checkbox" data-key="${d.key}" ${d.value === '1' ? 'checked' : ''}><span></span></label>`;
  } else if (d.type === 'choice') {
    control = `<select data-key="${d.key}">${d.options.map(([v, l]) => `<option value="${esc(v)}" ${v === d.value ? 'selected' : ''}>${htmlText(l)}</option>`).join('')}</select>`;
  } else if (d.type === 'int') {
    control = `<input type="number" inputmode="numeric" data-key="${d.key}" min="${d.min}" max="${d.max}" value="${esc(d.value)}">`;
  } else if (d.type === 'slider') {
    // Saved on release (change); the readout and fill follow the thumb while it moves (input).
    control = `<div class="slider"><input type="range" data-key="${d.key}" min="${d.min}" max="${d.max}" step="${d.step}" value="${esc(d.value)}" style="--fill:${sliderFill(d.value, d.min, d.max)}"><output>${esc(d.value)}</output></div>`;
  } else {
    control = `<input type="text" data-key="${d.key}" value="${esc(d.value)}" spellcheck="false" autocapitalize="off">`;
  }
  if (d.key === 'official_set_pieces') control = `<div class="row-buttons">${control}<button class="btn small" data-setpieces="1">${htmlText('Download')}</button></div>`;
  return `<div class="field"><div class="lbl">${htmlText(d.label)}${help}</div>${control}</div>`;
}

function sliderFill(value, min, max) {
  return ((Number(value) - min) / ((max - min) || 1) * 100).toFixed(1) + '%';
}

function onSettingChange(el) {
  const key = el.dataset.key;
  const value = el.type === 'checkbox' ? (el.checked ? '1' : '0') : el.value;
  const err = bridge ? bridge.set(key, value) : '';
  if (err) { toast(err); renderForms(); return; }
  if (key === 'language') {
    renderForms();
    kr.refresh();
    document.querySelector('[data-key="language"]')?.focus({preventScroll: true});
  }
  if (key === 'keep_downloads') $('deletePatches').checked = value !== '1';
  if (key === 'release_channel' || key === 'website_integration') { kr.loaded = {}; kr.refresh(); }
}

// ---- wiring ----
document.addEventListener('click', (e) => {
  const t = e.target.closest('button, a');
  if (!t) return;
  if (t.dataset.tab) { showTab(t.dataset.tab); return; }
  if (t.dataset.href) { e.preventDefault(); bridge && bridge.open(t.dataset.href); return; }
  if (t.dataset.install) { installWorkshop(t.dataset.install, t.dataset.name, t.dataset.url); return; }
  if (t.dataset.refresh === 'news') { loadNews(); return; }
  if (t.dataset.refresh === 'workshop') { loadWorkshop(); return; }
  if (t.dataset.license) { openModal(t.dataset.license, bridge ? bridge.license(t.dataset.license) : ''); return; }
  if (t.dataset.setpieces) { const err = bridge ? bridge.downloadSetPieces() : 'Preview'; if (err) toast(err); else { renderForms(); startedTask(''); showTab('play'); } return; }
});
document.addEventListener('change', (e) => { if (e.target.dataset && e.target.dataset.key) onSettingChange(e.target); });
document.addEventListener('input', (e) => {
  const el = e.target;
  if (el.type !== 'range') return;
  el.style.setProperty('--fill', sliderFill(el.value, Number(el.min), Number(el.max)));
  if (el.nextElementSibling) el.nextElementSibling.textContent = el.value;
});

$('pickFolder').onclick = () => bridge && bridge.pickFolder();
$('prepare').onclick = () => {
  if (!bridge) return;
  if (kr.progress.running || (kr.st && kr.st.running)) { bridge.cancel(); return; }
  const err = bridge.prepare();
  if (err) toast(err); else { kr.progress = { running: true }; setProgress(0, 'Starting…', ''); kr.refresh(); }
};
$('playOriginal').onclick = () => { const err = bridge ? bridge.play('original') : 'Preview'; if (err) toast(err); };
$('playKfx').onclick = () => { const err = bridge ? bridge.play('keeperfx') : 'Preview'; if (err) toast(err); };
$('updateNow').onclick = () => { const err = bridge ? bridge.update() : ''; if (err) toast(err); };

function startedTask(err) {
  if (err) { toast(err); return; }
  kr.progress = { running: true };
  setProgress(0, 'Starting…', '');
  kr.refresh();
}
$('rebuild').onclick = () => startedTask(bridge ? bridge.rebuild() : 'Preview');

// Version picker: the stable release or any alpha patch on keeperfx.net, newer or older.
// The player selects Endless Keeper builds here, never plain KeeperFX engine releases.
let branchRequest = 0, branchSelection = '', branchLocked = true;
let branchMessage = '', branchError = '';
function showBranchMessage(message, detail = '') {
  branchMessage = message;
  branchError = detail;
  $('branchStatus').textContent = tr(message) + (detail ? ' ' + statusText(detail) : '');
}
const branchOf = label => /Alpha|Hellhound/i.test(label || '') ? 'Alpha' : 'Beta';
function localChoices(s) {
  const select = $('ekBuild'), branch = $('ekBranch').value;
  select.replaceChildren();
  if (branchOf(s.app_version) === branch)
    select.add(new Option((s.app_version || tr('App')) + ' · ' + tr('Bundled'), 'builtin'));
  if (s.local_engine && branchOf(s.local_engine) === branch)
    select.add(new Option(s.local_engine + ' · ' + tr('Local'), 'local'));
  if (s.state.branch_engine && branchOf(s.selected_build) === branch)
    select.add(new Option(s.state.branch_engine.label, s.selected_build));
  if (Array.from(select.options).some(o => o.value === branchSelection)) select.value = branchSelection;
}
function enableBranchSwitch() {
  $('branchSwitch').disabled = branchLocked || !$('ekBuild').value ||
    ($('ekBuild').value === branchSelection && !kr.st.state.branch_incomplete && !kr.st.branch_missing);
}
function refreshBranchControls(s, locked) {
  const selection = s.state.branch_engine ? s.selected_build : s.local_engine && !s.state.use_bundled ? 'local' : 'builtin';
  branchLocked = locked;
  if (selection !== branchSelection) {
    branchSelection = selection;
    branchRequest++;
    $('ekBranch').value = branchOf(selection === 'local' ? s.local_engine : s.selected_build);
    localChoices(s);
    showBranchMessage('Use the same build as the world host.');
  }
  if (s.branch_missing) showBranchMessage('Engine missing. Select the build again to repair it.');
  if (s.state.branch_incomplete) showBranchMessage('Installation interrupted. Choose a build to retry.');
  $('ekBranch').disabled = $('ekBuild').disabled = $('branchRefresh').disabled = locked;
  enableBranchSwitch();
}
async function loadBranch() {
  if (!bridge || !kr.st) return;
  const branch = $('ekBranch').value, request = ++branchRequest;
  localChoices(kr.st);
  enableBranchSwitch();
  showBranchMessage('Checking Android builds…');
  try {
    const data = await kr.call(id => bridge.branches(id, branch));
    if (request !== branchRequest) return;
    const choices = $('ekBuild');
    data.builds.sort((a,b) => b.version.localeCompare(a.version, 'en', {numeric:true}));
    for (const b of data.builds)
      if (b.version !== kr.st.app_version && !Array.from(choices.options).some(o => o.value === b.version))
        choices.add(new Option(b.label, b.version));
    showBranchMessage(data.builds.length ? 'Use the same build as the world host.' :
      'No published Android builds on this branch yet.');
  } catch (e) {
    if (request === branchRequest) showBranchMessage('Cannot check builds.', e.message);
  }
  enableBranchSwitch();
}
$('ekBranch').onchange = $('branchRefresh').onclick = loadBranch;
$('ekBuild').onchange = enableBranchSwitch;
$('branchSwitch').onclick = () => startedTask(bridge.switchBranch($('ekBuild').value));

$('changeVersion').onclick = async () => {
  const box = $('versionList');
  if (!box.classList.contains('hidden')) { box.classList.add('hidden'); return; }
  box.innerHTML = `<p class="empty">${htmlText('Loading versions…')}</p>`;
  box.classList.remove('hidden');
  try {
    const d = await kr.call((id) => bridge.versions(id));
    const rows = [];
    const row = (version, label, meta, current) => rows.push(
      `<div class="vrow"><div class="body"><b>${esc(label)}</b><div class="meta">${esc(meta)}</div></div>`
      + (current ? `<span class="badge">${htmlText('installed')}</span>` : `<button class="btn small" data-version="${esc(version)}">${htmlText('Install')}</button>`)
      + '</div>');
    const st = d.stable || {};
    const mb = Math.round((Number(st.size_in_bytes) || 0) / 1048576);
    row('', tr('Stable') + ' ' + (st.version || ''), tr('Full release') + (mb ? ' · ' + mb + ' ' + tr('MB download') : ''), d.current === st.version);
    (d.alphas || []).forEach((a, i) => row(a.version, 'Alpha ' + a.version + (i === 0 ? ' (' + tr('newest') + ')' : ''),
      (a.date || '').slice(0, 10) + ' · ' + a.size + ' · ' + a.title, d.current === a.version));
    box.innerHTML = `<p class="hint">${htmlText('Saves and installed workshop items are kept. After changing the version, rebuild the game.')}</p>`
      + rows.join('');
    box.querySelectorAll('button[data-version]').forEach((b) => { b.onclick = () => startedTask(bridge.switchVersion(b.dataset.version)); });
  } catch (e) {
    box.innerHTML = `<p class="empty">${htmlText('Cannot load versions')}: ${esc(statusText(e.message))}</p>`;
  }
};
$('checkUpdate').onclick = () => { const err = bridge ? bridge.update() : ''; if (err) toast(err); else { toast('Checking for updates…'); showTab('play'); } };
$('importKfx').onclick = () => { const err = bridge ? bridge.importKfx() : 'Preview'; if (err) toast(err); };
$('exportKfx').onclick = () => { const err = bridge ? bridge.exportKfx() : 'Preview'; if (err) toast(err); else { startedTask(''); showTab('play'); } };
$('pickSaves').onclick = () => { const r = bridge ? bridge.pickSavesFolder() : 'Preview'; if (r) toast(r); };
$('appSaves').onclick = () => { const r = bridge ? bridge.useAppSaves() : 'Preview'; if (r) toast(r); };
$('exportLog').onclick = () => { const err = bridge ? bridge.exportLog() : 'Preview'; if (err) toast(err); else toast('Exporting the log…'); };
$('resetSettings').onclick = () => { if (bridge) { bridge.resetSettings(); renderForms(); kr.refresh(); toast('Settings reset to defaults.'); } };
$('modalClose').onclick = closeModal;
$('modal').addEventListener('click', (e) => { if (e.target.id === 'modal') closeModal(); });

renderForms();
kr.refresh();
