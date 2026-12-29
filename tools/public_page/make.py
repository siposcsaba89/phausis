"""Writes the content of the public repository: python tools/public_page/make.py FOLDER"""
import json
import os
import shutil
import sys
from pathlib import Path

from texts import ENGLISH, HUNGARIAN

OWNER = 'siposcsaba89'
REPOSITORY = OWNER + '/phausis-releases'
R = 'https://github.com/' + REPOSITORY
SITE = f'https://{OWNER}.github.io/phausis-releases/'
SERVER = os.environ.get('FEEDBACK_SERVER', '').rstrip('/')  # where tools/feedback_server runs. Without it the page has only the forms of GitHub
CONTACT = 'phausis@outlook.com'
if SERVER and not SERVER.startswith(('https://', 'http://127.0.0.1:')):
    raise SystemExit('FEEDBACK_SERVER needs https://')
ROOT = Path(__file__).resolve().parents[2]
KINDS = ('problem', 'camera', 'idea')


def items(l, t):
    return '\n'.join(t.format(*x) for x in l)


def top(d, kind):
    g = d.get
    is_feedback = kind == 'feedback'
    here = g('feedback') if is_feedback else '' if g('lang') == 'en' else g('file')
    other = g('otherfeedback') if is_feedback else g('otherfile')
    start = g('file') if is_feedback else ''
    return f'''<!DOCTYPE html>
<html lang="{g('lang')}">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Phausis RAW: {g('tag')}</title>
<meta name="description" content="{g('desc')}">
<link rel="alternate" hreflang="{g('other')}" href="{other}">
<link rel="icon" href="pictures/icon.svg">
<link rel="stylesheet" href="style.css">
<link rel="preload" href="fonts/inter.woff2" as="font" type="font/woff2" crossorigin>
<meta property="og:title" content="Phausis RAW: {g('tag')}">
<meta property="og:description" content="{g('desc')}">
<meta property="og:image" content="{SITE}pictures/share.jpg">
<meta property="og:type" content="website">
<link rel="canonical" href="{SITE}{here}">
</head>
<body>
<a class="skip" href="#main">{g('skip')}</a>
<nav class="bar"><div class="wrap"><a class="home" href="{start or '#'}"><img src="pictures/icon.svg" width="34" height="34" alt="">Phausis RAW</a>{items(d['nav'],'<a class="wide" href="'+start+'#{}">{}</a>')}<a class="wide" href="manual/{g('lang')}.html">{g('n_manual')}</a><a href="{start}#download">{g('n_dl')}</a><a href="{g('feedback')}">{g('n_feedback')}</a><a href="{other}" lang="{g('other')}" hreflang="{g('other')}">{g('othername')}</a></div></nav>'''


def github(d):
    g = d.get
    return f'''<p class="note">{g('n_account')}</p>
<div class="three">{items(d['write'], '<div><h3>{0}</h3><p>{1}</p><p class="act"><a class="button" data-form href="' + R + '/issues/new?template={3}">{2}</a></p></div>')}</div>
<p class="note">{g('n_write')}</p>
<p class="note">{g('n_mail').replace('CONTACT', f'<a href="mailto:{CONTACT}">{CONTACT}</a>')}</p>
<p class="note">{g('n_beta')} <a href="{R}/issues">{g('b_known')}</a></p>'''


def cards(d):
    g = d.get
    if not SERVER:
        return github(d)
    kinds = [(*card, kind) for card, kind in zip(d['write'], KINDS)]
    return f'''<div class="three">{items(kinds, '<div><h3>{0}</h3><p>{1}</p><p class="act"><a class="button" href="' + g('feedback') + '#kind={4}">{2}</a></p></div>')}</div>
<p class="note">{g('n_form')} <a href="{R}/issues">{g('b_known')}</a></p>'''


def form(d):
    g = d.get
    said = {name: d['f_' + name] for name in ('bad_files', 'sending', 'done', 'files_lost', 'files_failed', 'many', 'failed')}
    return f'''<noscript><p class="note">{g('f_script')}</p></noscript>
<form class="form" hidden>
<fieldset><legend>{g('f_kind')}</legend>{items(list(zip(KINDS, (card[0] for card in d['write']))), '<label><input type="radio" name="kind" value="{0}" required> {1}</label>')}</fieldset>
<label>{g('f_text')}<textarea name="text" rows="7" maxlength="10000" required></textarea></label>
<label>{g('f_camera')}<input name="camera" maxlength="200" placeholder="Canon EOS 77D"></label>
<label>{g('f_files')}<input name="files" type="file" multiple><small>{g('f_files_note')}</small></label>
<p class="known"></p>
<p class="note">{g('f_privacy')}</p>
<details><summary>{g('f_details')}</summary><p class="note">{g('f_rights').replace('CONTACT', f'<a href="mailto:{CONTACT}">{CONTACT}</a>')}</p></details>
<p><button class="button">{g('f_send')}</button></p>
<p class="state" role="status"></p>
</form>
<details><summary>{g('f_github')}</summary>
{github(d)}
</details>
<script>
const said = {json.dumps(said, ensure_ascii=False)};
const form = document.querySelector('.form'), state = form.querySelector('.state'), button = form.querySelector('button');
form.hidden = false;
const started = new URLSearchParams(location.hash.slice(1));
const chosen = [...form.elements.kind].find(input => input.value === started.get('kind'));
if (chosen)
    chosen.checked = true;
const endings = /[.](cr2|cr3|nef|nrw|arw|srf|sr2|raf|orf|ori|rw2|rwl|raw|pef|dng|jpe?g|png|webp|tiff?|zip|json)$/i;
let report = '', number = '', sent = new Set();
const send = (method, path, body, headers, progress) => new Promise((done, failed) => {{
    const request = new XMLHttpRequest();
    request.open(method, {json.dumps(SERVER)} + path);
    for (const [name, value] of Object.entries(headers))
        request.setRequestHeader(name, value);
    if (progress)
        request.upload.onprogress = event => progress(event.loaded / event.total);
    request.onload = () => request.status === 200 ? done(JSON.parse(request.responseText)) : failed(request.status);
    request.onerror = () => failed(0);
    request.send(body);
}});
addEventListener('beforeunload', event => {{
    if (button.disabled && button.isConnected)
        event.preventDefault();
}});
const finish = text => {{
    form.replaceChildren(state);
    state.textContent = text.replace('NUMBER', number);
}};
form.addEventListener('submit', async event => {{
    event.preventDefault();
    const files = [...form.elements.files.files];
    if (files.length > 5 || files.some(file => file.size > 200 * 1048576 || !file.size || !endings.test(file.name))) {{
        state.textContent = said.bad_files;
        return;
    }}
    button.disabled = true;
    state.textContent = said.sending;
    try {{
        if (!report) {{
            const fields = Object.fromEntries(['kind', 'text', 'camera'].map(name => [name, form.elements[name].value]));
            for (const name of ['version', 'computer'])
                fields[name] = (started.get(name) ?? '').slice(0, 100 * (name === 'version' ? 1 : 3));
            fields.language = document.documentElement.lang;
            ({{ report, number }} = await send('POST', '/report', JSON.stringify(fields), {{ 'Content-Type': 'application/json' }}));
            for (const input of form.querySelectorAll('textarea, input:not([type=file])'))
                input.type === 'radio' ? input.disabled = true : input.readOnly = true;
        }}
        for (const file of files.filter(file => !sent.has(file))) {{
            await send('PUT', '/file', file, {{ 'X-Report': report, 'X-Name': encodeURIComponent(file.name).replaceAll('%', '_'), 'Content-Type': 'application/octet-stream' }},
                part => {{
                    const text = file.name + ': ' + Math.floor(part * 10) * 10 + ' %';
                    if (state.textContent !== text)
                        state.textContent = text;
                }});
            sent.add(file);
        }}
        finish(said.done);
    }} catch (status) {{
        // A refused large file can look like a broken connection, so an empty one asks whether the report is still open.
        const lost = report && status === 0 && await send('PUT', '/file', '', {{ 'X-Report': report, 'X-Name': 'a.zip' }}).catch(answer => answer) === 404;
        if (lost || report && [404, 413, 415].includes(status)) {{
            finish(said.files_lost);
            return;
        }}
        state.textContent = (report ? said.files_failed : status === 429 ? said.many : said.failed).replace('NUMBER', number);
        button.disabled = false;
    }}
}});
</script>'''


def footer(d):
    g = d.get
    return f'''<footer><div class="wrap">
<p>{g('lic')} <a href="{R}/blob/main/{g('licfile')}">{g('lictext')}</a></p>
<p>{g('foot')} <a href="mailto:{CONTACT}">{CONTACT}</a></p>
</div></footer>'''


def feedback(d):
    g = d.get
    return f'''{top(d, 'feedback')}
<main id="main"><section class="water"><div class="wrap">
<h1>{g('h_feedback')}</h1><p class="lead">{g('p_feedback')}</p>
{form(d) if SERVER else '<p class="known"></p>' + github(d)}
</div></section></main>
{footer(d)}
<script>
const given = new URLSearchParams(location.hash.slice(1));
const known = ['version', 'computer'].map(name => [name, (given.get(name) ?? '').slice(0, 300)]).filter(entry => entry[1]);
if (known.length)
    document.querySelector('.known').textContent = '{g('known')} ' + known.map(entry => entry[1]).join(', ');
for (const link of document.querySelectorAll('[data-form]')) {{
    const address = new URL(link.href);
    if (!address.searchParams.get('template').startsWith('3'))
        for (const [name, value] of known)
            address.searchParams.set(name, value);
    link.href = address;
}}
for (const link of document.querySelectorAll('a[hreflang]'))
    link.href += location.hash;
</script>
</body>
</html>
'''


def page(d):
    g=d.get
    return f'''{top(d,'index' if g('lang')=='en' else 'hu')}
<main id="main">
<header class="wrap hero">
<div>
<h1>{g('h1')}</h1>
<p class="lead">{g('lead')}</p>
<div class="buttons"><a class="button" href="#download">{g('b_dl')}</a><a class="button quiet" href="#need">{g('b_need')}</a></div>
<p class="note">{g('beta')} <a href="#feedback">{g('beta_link')}</a></p>
</div>
<figure>
<div class="pull"><img src="pictures/gorge-after.jpg" width="1000" height="1500" alt="{g('a_after')}"><img class="before" src="pictures/gorge-before.jpg" width="1000" height="1500" alt="{g('a_before')}"><i></i><span>{g('before')}</span><span>{g('after')}</span><input type="range" min="0" max="100" value="38" aria-label="{g('a_pull')}"></div>
<figcaption>{g('c_pull')}</figcaption>
</figure>
</header>
<section class="water" id="about"><div class="wrap name">
<img src="pictures/icon.svg" width="1024" height="1024" loading="lazy" alt="{g('a_icon')}">
<div><h2>{g('h_name')}</h2><p class="lead">{g('p_name')}</p><p class="lead">{g('p_name2')}</p></div>
</div></section>
<section class="shade" id="what"><div class="wrap">
<h2>{g('h_what')}</h2><p class="lead">{g('p_what')}</p>
<div class="three">{items(d['what'],'<div><h3>{}</h3><p>{}</p></div>')}</div>
</div></section>
<section id="work"><div class="wrap">
<div class="show"><div><h2>{g('h_sort')}</h2><p>{g('p_sort')}</p><p>{g('p_sort2')}</p></div><img src="pictures/gallery-{g('lang')}.jpg" width="1600" height="1000" loading="lazy" decoding="async" alt="{g('a_gallery')}"></div>
<div class="show"><div><h2>{g('h_dev')}</h2><p>{g('p_dev')}</p><p>{g('p_dev2')}</p></div><img src="pictures/editor-{g('lang')}.jpg" width="1600" height="1000" loading="lazy" decoding="async" alt="{g('a_editor')}"></div>
</div></section>
<section class="shade" id="for"><div class="wrap">
<h2>{g('h_for')}</h2><p class="lead">{g('p_for')}</p>
<div class="two"><div><h3>{g('yes')}</h3><ul>{items(d['fit'],'<li>{}</li>')}</ul></div><div><h3>{g('no')}</h3><ul>{items(d['unfit'],'<li>{}</li>')}</ul></div></div>
</div></section>
<section id="all"><div class="wrap">
<h2>{g('h_all')}</h2>
<div class="three many">{items(d['all'],'<div><h3>{}</h3><p>{}</p></div>')}</div>
</div></section>
<section class="shade" id="android"><div class="wrap">
<h2>{g('h_and')}</h2><p class="lead">{g('p_and')}</p>
<div class="three">{items(d['android_parts'],'<div><h3>{}</h3><p>{}</p></div>')}</div>
<p class="note">{g('n_and')}</p>
</div></section>
<section class="water" id="speed"><div class="wrap">
<h2>{g('h_speed')}</h2><p class="lead">{g('p_speed')}</p>
<dl class="speeds">{items(d['speed'],'<div><dt>{1}</dt><dd>{0}</dd><dd>{2}</dd></div>')}</dl>
<p class="note">{g('n_speed')}</p>
</div></section>
<section id="how"><div class="wrap">
<h2>{g('h_how')}</h2><p class="lead">{g('p_how')}</p>
<ol class="steps">{items(d['steps'],'<li><h3>{}</h3><p>{}</p></li>')}</ol>
<div class="two">{items(d['tech'],'<div><h3>{}</h3><p>{}</p></div>')}</div>
</div></section>
<section class="shade" id="cameras"><div class="wrap">
<h2>{g('h_cam')}</h2><p class="lead">{g('p_cam')}</p>
<dl class="makers">{items(d['cam'],'<div><dt>{}</dt><dd>{}</dd></div>')}</dl>
<p class="note">{g('n_cam')}</p>
</div></section>
<section id="need"><div class="wrap">
<h2>{g('h_need')}</h2>
<dl class="makers">{items(d['need'],'<div><dt>{}</dt><dd>{}</dd></div>')}</dl>
</div></section>
<section class="shade" id="download"><div class="wrap">
<h2>{g('h_dl')}</h2>
<div class="three">
<div><h3>Windows</h3><p>{g('win')}</p><p>{g('win2')}</p></div>
<div><h3>Linux</h3><p>{g('linux')}</p><code>sh Phausis-<span data-version>{g('ver')}</span>-linux-x64.sh</code><p>{g('linux2')}</p></div>
<div><h3>Android</h3><p>{g('android')}</p><p><a href="{R}/releases">{g('b_rel')}</a></p></div>
</div>
<div class="buttons"><a class="button" href="{R}/releases" data-get>{g('b_rel')}</a><a class="button quiet" href="{R}/releases">{g('b_all')}</a></div>
<p class="note"><span data-sum></span> {g('n_dl2')}</p>
</div></section>
<section class="water" id="feedback"><div class="wrap">
<h2>{g('h_beta')}</h2><p class="lead">{g('p_beta')}</p>
{cards(d)}
</div></section>
<section class="shade" id="plans"><div class="wrap">
<h2>{g('h_plans')}</h2><p class="lead">{g('p_plans')}</p>
<dl class="makers">{items(d['plans'],'<div><dt>{}</dt><dd>{}</dd></div>')}</dl>
<p class="note">{g('n_plans')}</p>
</div></section>
<section id="questions"><div class="wrap">
<h2>{g('h_faq')}</h2>
{items(d['faq'],'<details><summary>{}</summary><p>{}</p></details>')}
</div></section>
</main>
{footer(d)}
<script>
for (const input of document.querySelectorAll('.pull input'))
    input.addEventListener('input', () => input.parentElement.style.setProperty('--at', input.value + '%'));
const agent = navigator.userAgent;

const names = {{ windows: ['Windows', 'setup.exe'], linux: ['Linux', 'linux-x64.sh'] }};
const system = /Windows/.test(agent) ? 'windows' : /Linux/.test(agent) && !/Android|CrOS|aarch64|arm/.test(agent) ? 'linux' : '';
if (!system)
    for (const link of document.querySelectorAll('[data-get]'))
        link.textContent = '{g('b_other')}';
const processor = system === 'windows' && navigator.userAgentData?.getHighEntropyValues
    ? navigator.userAgentData.getHighEntropyValues(['architecture']).then(values => values.architecture, () => '') : '';
if (system)
    Promise.all([fetch('https://raw.githubusercontent.com/{REPOSITORY}/main/latest.json').then(answer => answer.ok ? answer.json() : null), processor]).then(([list, architecture]) => {{
        // The version for ARM is an experiment, so it is only on the page with all downloads.
        if (list?.format !== 1 || architecture === 'arm')
            return;
        const version = (list?.final?.[system] ?? list?.beta?.[system])?.version;
        if (!/^[0-9]+[.][0-9]+[.][0-9]+(-beta[.][0-9]+)?$/.test(version ?? ''))
            return;
        const [name, ending] = names[system];
        for (const text of document.querySelectorAll('[data-version]'))
            text.textContent = version;
        for (const link of document.querySelectorAll('[data-get]')) {{
            link.href = `{R}/releases/download/v${{version}}/Phausis-${{version}}-${{ending}}`;
            link.textContent = `{g('b_get')} ${{name}} (${{version}})`;
            const sum = document.createElement('a');
            sum.href = link.href + '.sha256';
            sum.textContent = '{g('b_sum')}';
            document.querySelector('[data-sum]').replaceChildren(sum, '.');
        }}
    }}).catch(() => {{}});
</script>
</body>
</html>
'''


def copy_folder(source, target):
    for file in source.rglob('*'):
        if file.is_file():
            place = target / file.relative_to(source)
            place.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(file, place)


def main():
    target = Path(sys.argv[1])
    docs = target / 'docs'
    if target.exists() and any(target.iterdir()) and not (target / '.git').exists() and not (docs / 'index.html').exists():
        sys.exit(f'{target} has other files')
    public = ROOT / 'release' / 'public'
    copy_folder(public / 'docs', docs)
    copy_folder(ROOT / 'manual', docs / 'manual')
    copy_folder(public / 'ISSUE_TEMPLATE', target / '.github' / 'ISSUE_TEMPLATE')
    shutil.copy(public / 'README.md', target)
    for name in ('LICENCE.txt', 'LICENCE.hu.txt'):
        shutil.copy(ROOT / 'release' / name, target)
    (docs / '.nojekyll').touch()
    for d in (ENGLISH, HUNGARIAN):
        (docs / d['file']).write_text(page(d), encoding='utf-8')
        (docs / d['feedback']).write_text(feedback(d), encoding='utf-8')


main()
