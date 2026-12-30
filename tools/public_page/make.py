"""Writes the page of Phausis: python tools/public_page/make.py FOLDER"""
import json
import os
import shutil
import sys
from pathlib import Path

from texts import ENGLISH, HUNGARIAN

OWNER = 'siposcsaba89'
REPOSITORY = OWNER + '/phausis'
R = 'https://github.com/' + REPOSITORY
SITE = f'https://{OWNER}.github.io/phausis/'
SERVER = os.environ.get('FEEDBACK_SERVER', '').rstrip('/')  # where tools/feedback_server runs. Without it the page has only the forms of GitHub
CONTACT = 'phausis@outlook.com'
if SERVER and not SERVER.startswith(('https://', 'http://127.0.0.1:')):
    raise SystemExit('FEEDBACK_SERVER needs https://')
ROOT = Path(__file__).resolve().parents[2]
GITHUB = ('<svg class="icon" viewBox="0 0 16 16" width="20" height="20" aria-hidden="true"><path fill="currentColor" '
          'd="M6.766 11.328c-2.063-.25-3.516-1.734-3.516-3.656 0-.781.281-1.625.75-2.188-.203-.515-.172-1.609.063-2.062.625-.078 1.468.25 1.968.703.594-.187 1.219-.281 1.985-.281.765 0 1.39.094 1.953.265.484-.437 1.344-.765 1.969-.687.218.422.25 1.515.046 2.047.5.593.766 1.39.766 2.203 0 1.922-1.453 3.375-3.547 3.64.531.344.89 1.094.89 1.954v1.625c0 .468.391.734.86.547C13.781 14.359 16 11.53 16 8.03 16 3.61 12.406 0 7.984 0 3.563 0 0 3.61 0 8.031a7.88 7.88 0 0 0 5.172 7.422c.422.156.828-.125.828-.547v-1.25c-.219.094-.5.156-.75.156-1.031 0-1.64-.562-2.078-1.609-.172-.422-.36-.672-.719-.719-.187-.015-.25-.093-.25-.187 0-.188.313-.328.625-.328.453 0 .844.281 1.25.86.313.452.64.655 1.031.655s.641-.14 1-.5c.266-.265.47-.5.657-.656"/></svg>')  # From Octicons, MIT
KINDS = ('problem', 'camera', 'idea')


def get(d, system, file):
    return (f'<p class="act"><a class="button quiet" href="{R}/releases" data-system="{system}" data-file="{file}">{d["b_get"]}</a> '
            f'<a class="sum" hidden>{d["b_sum"]}</a></p>')


def install(d, text):
    return f'<details class="install"><summary>{d["b_how"]}</summary><p>{text}</p></details>'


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
<nav class="bar"><div class="wrap"><a class="home" href="{start or '#'}"><img src="pictures/icon.svg" width="34" height="34" alt="">Phausis RAW</a>{items(d['nav'],'<a class="wide" href="'+start+'#{}">{}</a>')}<a class="wide" href="manual/{g('lang')}.html">{g('n_manual')}</a><a href="{start}#download">{g('n_dl')}</a><a href="{g('feedback')}">{g('n_feedback')}</a><a href="{other}" lang="{g('other')}" hreflang="{g('other')}">{g('othername')}</a><a class="github" href="{R}" aria-label="{g('b_code')}" title="{g('b_code')}">{GITHUB}</a></div></nav>'''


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
<p>{g('lic')} <a href="{R}/blob/HEAD/release/{g('licfile')}">{g('lictext')}</a></p>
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
<header class="wrap intro">
<h1>{g('h1')}</h1>
<p class="lead">{g('lead')}</p>
<div class="buttons"><a class="button" href="#download">{g('b_dl')}</a><a class="button quiet" href="#cameras">{g('b_cam')}</a><a class="button quiet" href="{R}">{GITHUB}{g('b_code')}</a></div>
<p class="note">{g('facts')}</p>
<img src="pictures/editor-{g('lang')}.jpg" width="1600" height="1000" alt="{g('a_editor')}">
</header>
<section class="shade" id="download"><div class="wrap">
<h2>{g('h_dl')}</h2>
<p class="note"><span data-before>{g('n_dl2')}</span><span data-new hidden>{g('n_new')} <b data-version></b>.</span> <a href="{R}/releases">{g('b_all')}</a></p>
<div class="two">
<div id="get-windows"><h3>Windows</h3><p>{g('s_win')}</p>{get(d,'windows','setup.exe')}{install(d,g('win'))}</div>
<div id="get-linux"><h3>Linux</h3><p>{g('s_linux')}</p>{get(d,'linux','linux-x64.sh')}{install(d,g('linux')+' <code>sh Phausis-<span data-version>'+g('ver')+'</span>-linux-x64.sh</code> '+g('linux2'))}</div>
<div id="get-android"><h3>Android</h3><p>{g('s_android')}</p>{get(d,'android','android.apk')}{install(d,g('android'))}</div>
<div id="get-arm"><h3>{g('h_arm')}</h3><p>{g('s_arm')}</p>{get(d,'arm','arm64-setup.exe')}{install(d,g('win2'))}</div>
</div>
<p class="note">{g('beta')} <a href="#need">{g('b_need')}</a></p>
</div></section>
<section class="water" id="feedback"><div class="wrap">
<h2>{g('h_beta')}</h2><p class="lead">{g('p_beta')}</p>
{cards(d)}
</div></section>
<section id="why"><div class="wrap">
<h2>{g('h_why')}</h2>
<div class="two">{items(d['why'],'<div><h3>{}</h3><p>{}</p></div>')}</div>
</div></section>
<section class="shade" id="all"><div class="wrap">
<h2>{g('h_all')}</h2>
<div class="two"><div><h3>{g('yes')}</h3><ul>{items(d['can'],'<li>{}</li>')}</ul></div><div id="cannot"><h3>{g('no')}</h3><ul>{items(d['cannot'],'<li>{}</li>')}</ul></div></div>
<p class="note">{g('n_all')} <a href="manual/{g('lang')}.html">{g('b_manual')}</a></p>
</div></section>
<section id="android"><div class="wrap">
<h2>{g('h_and')}</h2><p class="lead">{g('p_and')}</p><p class="lead">{g('p_and2')}</p>
<img class="wide-picture" src="pictures/tablet-{g('lang')}.jpg" width="1800" height="1202" loading="lazy" decoding="async" alt="{g('a_tablet')}"><p class="note">{g('c_tablet')}</p>
</div></section>
<section class="shade" id="cameras"><div class="wrap">
<h2>{g('h_cam')}</h2><p class="lead">{g('p_cam')}</p>
<dl class="makers">{items(d['cam'],'<div><dt>{}</dt><dd>{}</dd></div>')}</dl>
</div></section>
<section id="need"><div class="wrap">
<h2>{g('h_need')}</h2>
<dl class="makers">{items(d['need'],'<div><dt>{}</dt><dd>{}</dd></div>')}</dl>
</div></section>
<section class="shade" id="how"><div class="wrap">
<h2>{g('h_how')}</h2>
<dl class="makers">{items(d['how'],'<div><dt>{}</dt><dd>{}</dd></div>')}</dl>
</div></section>
<section id="story"><div class="wrap">
<h2>{g('h_story')}</h2><p class="lead">{g('lead3')}</p>
</div></section>
<section class="shade" id="questions"><div class="wrap">
<h2>{g('h_faq')}</h2>
{items(d['faq'],'<details><summary>{}</summary><p>{}</p></details>')}
</div></section>
<section id="thanks"><div class="wrap">
<h2>{g('h_thanks')}</h2><p class="lead">{g('p_thanks')}</p>
</div></section>
</main>
{footer(d)}
<script>
const agent = navigator.userAgent;
const here = /Android/.test(agent) ? 'android' : /Windows/.test(agent) ? 'windows' : /Linux/.test(agent) && !/CrOS|aarch64|arm/.test(agent) ? 'linux' : '';
const highlight = system => {{
    for (const link of document.querySelectorAll('[data-file]'))
        link.classList.toggle('quiet', link.dataset.system !== system);
    if (system)
        document.querySelector('.intro .button').href = '#get-' + system;
}};
highlight(here);
if (here === 'windows')
    navigator.userAgentData?.getHighEntropyValues?.(['architecture']).then(values => values.architecture === 'arm' && highlight('arm'), () => {{}});
fetch('latest.json').then(answer => answer.ok ? answer.json() : null).then(list => {{
    const version = (list?.final?.windows ?? list?.beta?.windows)?.version;
    if (list?.format !== 1 || !/^[0-9]+[.][0-9]+[.][0-9]+(-beta[.][0-9]+)?$/.test(version ?? ''))
        return;
    document.querySelector('[data-before]').hidden = true;
    document.querySelector('[data-new]').hidden = false;
    for (const text of document.querySelectorAll('[data-version]'))
        text.textContent = version;
    for (const link of document.querySelectorAll('[data-file]')) {{
        link.href = `{R}/releases/download/v${{version}}/Phausis-${{version}}-${{link.dataset.file}}`;
        const sum = link.nextElementSibling;
        sum.href = link.href + '.sha256';
        sum.hidden = false;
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
    if target.exists() and any(target.iterdir()) and not (target / 'index.html').exists():
        sys.exit(f'{target} has other files')
    copy_folder(ROOT / 'release' / 'public' / 'docs', target)
    copy_folder(ROOT / 'manual', target / 'manual')
    for d in (ENGLISH, HUNGARIAN):
        (target / d['file']).write_text(page(d), encoding='utf-8')
        (target / d['feedback']).write_text(feedback(d), encoding='utf-8')


main()
