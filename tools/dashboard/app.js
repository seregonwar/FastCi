'use strict';

const $ = (id) => document.getElementById(id);

/* Builds an element. Text always goes in as text nodes: GitHub data is never parsed as HTML. */
function h(tag, props, ...children) {
  const el = document.createElement(tag);
  for (const [k, v] of Object.entries(props || {})) {
    if (k in el) el[k] = v; else el.setAttribute(k, v);
  }
  el.append(...children.flat().filter((c) => c != null && c !== false));
  return el;
}

async function api(path, params, signal) {
  let res;
  try {
    res = await fetch(`/api/${path}?${new URLSearchParams(params)}`, { signal });
  } catch (e) {
    if (e.name === 'AbortError') throw e;
    throw new Error('The dashboard server is not running. Start it again and refresh.');
  }
  const body = await res.json();
  if (!res.ok) throw new Error(body.error);
  return body;
}

/* ---- Formatting ---- */

function time(s) {
  if (s < 0) return `−${time(-s)}`;
  if (s === 0) return '0 s';
  if (s < 0.9995) return `${(s * 1000).toFixed(s < 0.01 ? 1 : 0)} ms`;
  if (s < 59.95) return `${s.toFixed(1)} s`;
  const t = Math.round(s);
  const hours = Math.floor(t / 3600), min = Math.floor(t / 60) % 60;
  return hours ? `${hours} h ${min} min` : `${min} min ${t % 60} s`;
}
const span = (from, to) => Math.max(0, (new Date(to) - new Date(from)) / 1000);
const date = (iso) => new Date(iso).toLocaleString('en', { dateStyle: 'medium', timeStyle: 'short' });
const count = (n, one, many = `${one}s`) => `${n.toLocaleString('en')} ${n === 1 ? one : many}`;
const sum = (list, f) => list.reduce((t, x) => t + f(x), 0);

function runTime(r) {
  return time(span(r.started, r.status === 'completed' ? r.updated : Date.now()));
}

function status(x) {
  const done = x.status === 'completed';
  const state = done ? x.conclusion || 'unknown' : x.status;
  const [kind, icon] = !done ? ['run', '●']
    : state === 'success' ? ['ok', '✓']
    : ['failure', 'timed_out', 'startup_failure'].includes(state) ? ['bad', '✕'] : ['off', '–'];
  return h('span', { className: `status ${kind}` },
    h('span', { ariaHidden: 'true' }, icon), ' ', state.replaceAll('_', ' '));
}

const message = (title, ...text) => h('section', { className: 'message' }, h('h2', {}, title), ...text);
const link = (href, text) => h('a', { href, target: '_blank', rel: 'noopener' }, text);

/* ---- State: the address is #/account/owner/repo/run ---- */

let accounts = [], repos = [], reposOf = null, request = new AbortController();
const route = () => {
  const [account, owner, repo, run] = location.hash.slice(2).split('/').map(decodeURIComponent);
  return { account, repo: owner && repo ? `${owner}/${repo}` : null, run };
};
const href = (...parts) => `#/${parts.join('/')}`;

function setMenu(open) {
  document.body.classList.toggle('menu-open', open);
  $('menu').ariaExpanded = String(open);
}

async function render({ reload = false } = {}) {
  request.abort();
  const { signal } = (request = new AbortController());
  const main = $('main');
  setMenu(false);
  try {
    if (reload || !accounts.length) {
      main.replaceChildren(message('Loading accounts…'));
      accounts = await api('accounts', {}, signal);
    }
    const { account: asked, repo, run } = route();
    const account = accounts.find((a) => a.login === asked) || accounts.find((a) => a.active) || accounts[0];
    drawAccounts(account);
    if (!account) {
      $('title').textContent = 'FastCi';
      $('repos').replaceChildren();
      main.replaceChildren(message('No GitHub account',
        h('p', {}, 'The dashboard uses the accounts of GitHub CLI. Sign in from a terminal, then refresh.'),
        h('pre', {}, 'gh auth login')));
      return;
    }
    if (reload || reposOf !== account.login) {
      reposOf = null;
      repos = [];
      $('title').textContent = account.login;
      $('repos').replaceChildren(h('p', {}, 'Loading projects…'));
      main.replaceChildren(message('Loading projects…'));
      try {
        repos = await api('repos', { account: account.login }, signal);
      } catch (e) {
        if (e.name !== 'AbortError') $('repos').replaceChildren(h('p', {}, 'Projects could not be loaded.'));
        throw e;
      }
      reposOf = account.login;
    }
    const current = asked === account.login ? repo : null;
    drawRepos(account.login, current);
    $('title').textContent = current || account.login;
    if (!repos.length && !current) {
      main.replaceChildren(message('No projects', h('p', {}, `${account.login} has no repositories on GitHub.`)));
    } else if (!current) {
      main.replaceChildren(message('Choose a project', h('p', {}, 'Its CI runs appear here.')));
    } else if (run) {
      main.replaceChildren(message('Reading job logs…', h('p', {}, 'Large runs can take a few seconds.')));
      const detail = await api('run', { account: account.login, repo: current, id: run }, signal);
      main.replaceChildren(...drawDetail(detail, href(account.login, current)));
    } else {
      main.replaceChildren(message('Loading CI runs…'));
      await drawRuns(main, account.login, current, signal);
    }
  } catch (e) {
    if (e.name === 'AbortError') return;
    main.replaceChildren(message('Something went wrong', h('p', { className: 'error', role: 'alert' }, e.message)));
  }
}

/* ---- Sidebar ---- */

function drawAccounts(current) {
  const row = (a) => [h('span', { className: 'avatar', ariaHidden: 'true' }, a.login[0].toUpperCase()),
    h('span', { className: 'login' }, a.login, !a.ok && h('small', {}, 'Sign in again with gh'))];
  $('accounts').open = false;
  $('accounts').querySelector('summary').replaceChildren(
    ...(current ? row(current) : [h('span', { className: 'login' }, 'No account')]),
    h('span', { ariaHidden: 'true' }, '⇅'));
  $('accounts').querySelector('.menu').replaceChildren(
    ...accounts.map((a) => h('a', { href: href(a.login), ...(a === current && { ariaCurrent: 'true' }) }, row(a))),
    h('p', {}, 'Add an account with ', h('code', {}, 'gh auth login'), ', then refresh.'));
}

function drawRepos(account, current) {
  const text = $('filter').value.trim().toLowerCase();
  const shown = repos.filter((r) => r.name.toLowerCase().includes(text));
  $('repos').replaceChildren(...(shown.length ? shown.map((r) => {
    const [owner, name] = r.name.split('/');
    return h('a', { href: href(account, r.name), title: r.name, ...(r.name === current && { ariaCurrent: 'page' }) },
      h('span', {}, name), h('small', {}, owner, r.private && ' · private'));
  }) : [h('p', {}, repos.length ? 'No project matches.' : 'No projects.')]));
}

/* ---- CI list ---- */

async function drawRuns(main, account, repo, signal) {
  let page = 1;
  const first = await api('runs', { account, repo, page }, signal);
  if (!first.runs.length) {
    main.replaceChildren(message('No CI runs', h('p', {}, 'GitHub Actions has not run in this project yet.')));
    return;
  }
  const row = (r) => h('li', {}, h('a', { href: href(account, repo, r.id) },
    status(r),
    h('span', { className: 'run-title' }, h('strong', {}, r.title), h('small', {}, `${r.workflow} #${r.number}`)),
    h('code', { title: r.branch || '' }, r.branch || '–'),
    h('span', { className: 'num' }, runTime(r)),
    h('time', { dateTime: r.started }, date(r.started))));
  const list = h('ul', { className: 'runs' }, first.runs.map(row));
  const more = h('button', { type: 'button', hidden: !first.more }, 'Load older runs');
  const error = h('p', { className: 'error', role: 'alert' });
  more.onclick = async () => {
    more.disabled = true;
    error.textContent = '';
    try {
      const next = await api('runs', { account, repo, page: page + 1 }, signal);
      page += 1;
      list.append(...next.runs.map(row));
      more.hidden = !next.more;
    } catch (e) {
      if (e.name !== 'AbortError') error.textContent = e.message;
    }
    more.disabled = false;
  };
  main.replaceChildren(
    h('div', { className: 'runs-head', ariaHidden: 'true' },
      ...['Status', 'Run', 'Branch', 'Duration', 'Started'].map((t) => h('span', {}, t))),
    list, error, more);
}

/* ---- CI detail ---- */

const SETUP = `- uses: seregonwar/FastCi@v0.5.0
  with:
    enable-cmake-launcher: 'true'
- run: fastci stats --json   # before the build
# ... build steps ...
- run: fastci stats --json   # after the build
  if: always()`;

const NOTES = {
  single: 'Only one cache snapshot in the log. Its totals cover every run that shared the cache, so this run cannot be told apart.',
  reset: 'The cache statistics were reset during the job, so this run cannot be told apart.',
};

function drawDetail({ run, jobs }, back) {
  const withData = jobs.filter((j) => j.saved_s != null);
  const pipelines = jobs.flatMap((j) => j.pipelines || []);
  const caches = jobs.flatMap((j) => j.caches || []).filter((c) => !c.note);
  const unread = jobs.filter((j) => j.error).length;
  const saved = sum(withData, (j) => j.saved_s);
  const hits = sum(caches, (c) => c.hits + c.remote_hits);
  const cacheable = hits + sum(caches, (c) => c.misses);
  const reused = sum(pipelines, (p) => p.reused);
  const steps = reused + sum(pipelines, (p) => p.executed + p.failed);

  const hero = withData.length
    ? h('section', { className: 'hero' },
        h('h2', {}, 'Time saved by FastCi ', h('span', { className: 'tag' }, 'Estimate')),
        h('p', { className: 'big' }, time(saved)),
        h('p', {}, `Compute time not spent, added up over ${count(withData.length, 'job')}. `
          + 'Jobs and compilers run in parallel, so the run itself gets shorter by less than this.'
          + (unread ? ` Not included: ${count(unread, 'job log')} that could not be read.` : '')))
    : message(
        jobs.some((j) => j.uses_fastci) ? 'FastCi ran, but published no savings'
          : unread ? 'No FastCi data could be read'
          : run.status !== 'completed' ? 'No FastCi data yet' : 'No FastCi data in this run',
        h('p', {}, unread ? `${count(unread, 'job log')} could not be read.`
          : run.status !== 'completed' ? 'Logs can be read when a job finishes. Refresh later.'
          : 'The dashboard reads the job logs. To see savings here, use fastci run, or print the cache statistics before and after the build:'),
        !unread && run.status === 'completed' && h('pre', {}, SETUP));

  const tile = (label, value, note) => h('div', {}, h('dt', {}, label), h('dd', {}, value, note && h('small', {}, note)));
  const max = Math.max(...withData.map((j) => j.saved_s), 0);
  const ordered = [...jobs].sort((a, b) => (b.saved_s ?? -Infinity) - (a.saved_s ?? -Infinity) || 0);
  return [
    h('p', {}, h('a', { href: back }, '← All runs')),
    h('div', { className: 'run-head' }, h('h2', {}, run.title),
      h('p', {}, status(run), ` ${run.workflow} #${run.number} · `, h('code', {}, run.branch || '–'),
        ` · ${run.event.replaceAll('_', ' ')} · ${date(run.started)} · `, link(run.url, 'Open on GitHub'))),
    hero,
    h('dl', { className: 'tiles' },
      tile('Run duration', runTime(run)),
      tile('Compiler cache hits', cacheable ? `${Math.round(100 * hits / cacheable)}%` : 'No data',
        cacheable > 0 && `${hits.toLocaleString('en')} of ${count(cacheable, 'cacheable call')}`),
      tile('Pipeline steps reused', steps ? `${reused} of ${steps}` : 'No data',
        steps > 0 && `in ${count(pipelines.length, 'fastci run')}`)),
    h('h2', {}, 'Jobs'),
    h('p', { className: 'hint' }, withData.length ? 'Bars show the time saved in each job. Open a job for its details.' : 'Open a job for its details.'),
    h('div', { className: 'jobs' }, ordered.map((j) => drawJob(j, max))),
    withData.length > 0 && drawMethod(),
  ].filter(Boolean);
}

function drawJob(j, max) {
  const bar = h('span', { className: 'bar', ariaHidden: 'true' });
  if (j.saved_s > 0) {
    bar.append(h('span', {}));
    bar.firstChild.style.width = `${100 * j.saved_s / max}%`;
  }
  const body = [];
  if (j.error) body.push(h('p', { className: 'error' }, j.error));
  else if (j.status !== 'completed') body.push(h('p', {}, 'The log can be read when the job finishes.'));
  else if (!j.uses_fastci) body.push(h('p', {}, 'No FastCi data in this job.'));
  else if (!j.pipelines.length && !j.caches.length) {
    body.push(h('p', {}, 'This job set up FastCi, but its log has no FastCi numbers.'));
  }
  (j.caches || []).forEach((c) => body.push(...drawCache(c)));
  if (j.pipelines?.length) {
    body.push(h('div', { className: 'scroll' }, h('table', {},
      h('thead', {}, h('tr', {}, ['fastci run', 'Result', 'Executed', 'Reused', 'Failed', 'Skipped', 'Took', 'Saved']
        .map((t) => h('th', { scope: 'col' }, t)))),
      h('tbody', {}, j.pipelines.map((p) => h('tr', {},
        [p.name, p.ok ? 'pass' : 'fail', p.executed, p.reused, p.failed, p.skipped, time(p.wall_s), time(p.saved_s)]
          .map((v) => h('td', {}, String(v)))))))));
  }
  body.push(h('p', {}, link(j.url, 'Open job on GitHub')));
  return h('details', {},
    h('summary', {}, status(j), h('strong', {}, j.name),
      h('span', { className: 'num' }, j.completed && j.conclusion !== 'skipped' ? time(span(j.started, j.completed)) : '–'),
      bar, h('span', { className: 'num saved' }, j.saved_s == null ? 'no data' : `${time(j.saved_s)} saved`)),
    h('div', { className: 'job-body' }, body));
}

function drawCache(c) {
  if (c.note) return [h('p', {}, NOTES[c.note])];
  const parts = [['hit', 'Hits', c.hits + c.remote_hits], ['miss', 'Misses', c.misses],
    ['none', 'Not cacheable', c.uncacheable], ['fail', 'Failed', c.failed]];
  const reasons = Object.entries(c.reasons).sort((a, b) => b[1] - a[1]);
  const split = h('div', { className: 'split', ariaHidden: 'true' }, parts.filter((p) => p[2]).map(([kind, name, n]) => {
    const el = h('span', { className: kind, title: `${name}: ${n}` });
    el.style.flexGrow = n;
    return el;
  }));
  return [
    h('h3', {}, 'Compiler cache'), split,
    h('ul', { className: 'legend' }, parts.map(([kind, name, n]) =>
      h('li', {}, h('span', { className: kind, ariaHidden: 'true' }), `${name} `, h('strong', {}, n.toLocaleString('en')),
        kind === 'hit' && c.remote_hits > 0 && ` (${c.remote_hits} remote)`))),
    c.saved_s == null
      ? h('p', {}, 'Time saved is unknown: the cache has no compile times to compare the hits with, or hits took longer than compiling.')
      : h('p', {}, `Estimated time saved: ${time(c.saved_s)}`),
    reasons.length > 0 && h('p', {}, 'Why not cacheable: ', reasons.map(([r, n]) => `${r} (${n})`).join(', ')),
  ].filter(Boolean);
}

const drawMethod = () => h('details', { className: 'method' },
  h('summary', {}, 'How this estimate is made'),
  h('ul', {},
    h('li', {}, h('strong', {}, 'Pipeline steps: '), 'the duration FastCi recorded when it last executed each reused step, as printed by fastci run. Restoring the step from the cache is not subtracted.'),
    h('li', {}, h('strong', {}, 'Compiler cache: '), 'hits in this job × the average time of a real compile in the same cache, minus the time spent on the hits. It comes from the first and last fastci stats --json in the job log.'),
    h('li', {}, 'Restoring and saving the cache between runs (actions/cache) is not counted.')));

/* ---- Events ---- */

$('filter').oninput = () => drawRepos(reposOf, route().repo);
$('refresh').onclick = () => render({ reload: true });
$('menu').onclick = () => setMenu(!document.body.classList.contains('menu-open'));
$('shade').onclick = () => setMenu(false);
document.addEventListener('keydown', (e) => {
  if (e.key !== 'Escape') return;
  setMenu(false);
  $('accounts').open = false;
});
document.addEventListener('click', (e) => { if (!$('accounts').contains(e.target)) $('accounts').open = false; });
window.addEventListener('hashchange', () => render());

const root = document.documentElement;
const theme = localStorage.getItem('fastci-theme');
if (theme) root.dataset.theme = theme;
$('theme').onclick = () => {
  const dark = root.dataset.theme ? root.dataset.theme === 'dark' : matchMedia('(prefers-color-scheme: dark)').matches;
  root.dataset.theme = dark ? 'light' : 'dark';
  localStorage.setItem('fastci-theme', root.dataset.theme);
};

render();
