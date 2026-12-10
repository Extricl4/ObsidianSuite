#!/usr/bin/env python3
"""
CERBERUS · builds the plugin's window from the design.

    python3 cerberus/tools/make_ui.py

Reads  cerberus/ui/Main.dc.html   (the design canvas artboard "CERBERUS · UI v1", exactly as
                                   it is on the canvas: template + logic in one file)
Writes cerberus/WebUI/index.html  (one self-contained page: Preact + htm, the Inter font, no network)
       cerberus/Tests/presets.json (the factory presets, for the engine test)

The design file is a "Design Component": HTML with {{holes}}, <sc-for> and <sc-if>, and a logic class
(`class Component extends DCLogic`) with renderVals(). This script turns the template into an htm
tagged template and gives the logic a tiny DCLogic (a Preact component whose render() is the template),
so the logic runs unchanged. In the plugin, window.__JUCE__ exists and the logic talks to the engine
(see `hostApi`, `call`, `fromHost` in the design file); on the canvas it simply plays by itself.
"""
import base64, json, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = os.path.join(ROOT, 'ui', 'Main.dc.html')
OUT = os.path.join(ROOT, 'WebUI', 'index.html')
PRESETS = os.path.join(ROOT, 'Tests', 'presets.json')
VENDOR = os.path.join(HERE, 'vendor')
W, H = 1140, 800


def between(s, a, b, start=0):
    i = s.index(a, start) + len(a)
    j = s.index(b, i)
    return s[i:j], j


def convert_template(t):
    """DC template -> htm template body. Top-level names become V.name; loop variables stay."""
    out, stack, pos = [], [], 0
    token = re.compile(
        r'(?P<attr>=\"\{\{\s*(?P<attrv>[^}]+?)\s*\}\}\")'
        r'|(?P<forO><sc-for\b[^>]*>)|(?P<forC></sc-for>)'
        r'|(?P<ifO><sc-if\b[^>]*>)|(?P<ifC></sc-if>)'
        r'|(?P<hole>\{\{\s*(?P<holev>[^}]+?)\s*\}\})')

    def ref(path):
        path = path.strip()
        if path in ('true', 'false') or re.fullmatch(r'-?\d+(\.\d+)?', path):
            return path
        if not re.fullmatch(r'[A-Za-z_$][\w$]*(\.[\w$]+)*', path):
            raise SystemExit('make_ui: a hole must be a dotted name, got {{%s}}' % path)
        head = path.split('.')[0]
        return path if head in stack else 'V.' + path

    for m in token.finditer(t):
        out.append(t[pos:m.start()])
        pos = m.end()
        if m.group('attr'):
            out.append('=${%s}' % ref(m.group('attrv')))
        elif m.group('forO'):
            tag = m.group('forO')
            lst = re.search(r'list="\{\{\s*([^}]+?)\s*\}\}"', tag).group(1)
            var = re.search(r'\bas="([A-Za-z_$][\w$]*)"', tag).group(1)
            out.append('${(%s||[]).map((%s)=>html`' % (ref(lst), var))
            stack.append(var)
        elif m.group('forC'):
            out.append('`)}')
            stack.pop()
        elif m.group('ifO'):
            val = re.search(r'value="\{\{\s*([^}]+?)\s*\}\}"', m.group('ifO')).group(1)
            out.append('${(%s)?html`' % ref(val))
            stack.append(None)
        elif m.group('ifC'):
            out.append('`:null}')
            stack.pop()
        else:
            out.append('${%s}' % ref(m.group('holev')))
    out.append(t[pos:])
    s = ''.join(out)
    if stack:
        raise SystemExit('make_ui: unbalanced <sc-for>/<sc-if>')
    # React/DC event names -> DOM (Preact) names
    s = s.replace('onDoubleClick=', 'onDblClick=')
    s = re.sub(r'(<input\b[^>]*type="text"[^>]*?)onChange=', r'\1onInput=', s)
    # htm needs void elements closed
    s = re.sub(r'<(input|img|br|hr)\b([^>]*?)(?<!/)>', r'<\1\2 />', s)
    s = re.sub(r'\n\s*', '\n', s).strip()
    if '`' in re.sub(r'html`|`\)\}|`:null\}', '', s):
        raise SystemExit('make_ui: a stray backtick in the template')
    return s


def font_faces():
    css = []
    for w in (400, 500, 600, 700):
        with open(os.path.join(VENDOR, 'fonts', 'inter-latin-%d-normal.woff2' % w), 'rb') as f:
            b64 = base64.b64encode(f.read()).decode('ascii')
        css.append("@font-face{font-family:Inter;font-style:normal;font-weight:%d;font-display:block;"
                   "src:url(data:font/woff2;base64,%s) format('woff2')}" % (w, b64))
    return '\n'.join(css)


def main():
    with open(SRC, encoding='utf-8') as f:
        src = f.read()
    helmet, _ = between(src, '<helmet>', '</helmet>')
    style = '\n'.join(re.findall(r'<style>(.*?)</style>', helmet, re.S))
    body, _ = between(src, '</helmet>', '</x-dc>')
    m = re.search(r"<script type=\"text/x-dc\" data-dc-script data-props='(.*?)'>(.*?)</script>", src, re.S)
    if not m:
        raise SystemExit('make_ui: no logic script found')
    props = json.loads(m.group(1).replace('&#39;', "'").replace('&amp;', '&'))
    logic = m.group(2).strip()
    defaults = {k: v.get('default') for k, v in props.items() if not k.startswith('$') and isinstance(v, dict)}
    tpl = convert_template(body)
    with open(os.path.join(VENDOR, 'htm-preact-standalone.umd.js'), encoding='utf-8') as f:
        preact = f.read().strip()

    page = f"""<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>CERBERUS</title>
<!-- Built by tools/make_ui.py from ui/Main.dc.html. Do not edit by hand: edit the design and run the script. -->
<!-- Preact + htm (MIT / Apache-2.0, tools/vendor/LICENSE-htm.txt); Inter (SIL OFL 1.1, tools/vendor/fonts/). -->
<style>
{font_faces()}
html,body{{margin:0;width:100%;height:100%;overflow:hidden;background:#161519}}
#app{{position:absolute;left:0;top:0;width:{W}px;height:{H}px;transform-origin:0 0}}
</style>
<style>
{style.strip()}
</style>
</head>
<body>
<div id="app"></div>
<script>{preact}</script>
<script>
(function () {{
'use strict';
const {{ html, render, Component: PreactComponent }} = window.htmPreact;
class DCLogic extends PreactComponent {{ render() {{ return TEMPLATE(this.renderVals()); }} }}
{logic}
function TEMPLATE(V) {{ return html`{tpl}`; }}
const app = document.getElementById('app');
function fit() {{
  const s = Math.min(window.innerWidth / {W}, window.innerHeight / {H}) || 1;
  app.style.transform = 'scale(' + s + ')';
  app.style.left = Math.max(0, (window.innerWidth - {W} * s) / 2) + 'px';
  app.style.top = Math.max(0, (window.innerHeight - {H} * s) / 2) + 'px';
}}
window.addEventListener('resize', fit); fit();
document.addEventListener('contextmenu', e => {{ if (!(e.target && e.target.tagName === 'INPUT')) e.preventDefault(); }});
render(html`<${{Component}} ...${{{json.dumps(defaults)}}} />`, app);
}})();
</script>
</body>
</html>
"""
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8') as f:
        f.write(page)
    print('wrote', os.path.relpath(OUT, os.path.dirname(ROOT)), '(%d KB)' % (len(page.encode('utf-8')) // 1024))

    # the factory presets, for the engine test (node evaluates the design's own FP table)
    fp = re.search(r'\nconst PD=.*?;\n', logic)
    fpm = re.search(r'\nconst FP=\[.*?\];\n', logic, re.S)
    eqd = re.search(r'\nconst P=\{.*?\};\n', logic, re.S)
    if fpm and eqd:
        js = eqd.group(0) + (fp.group(0) if fp else '') + fpm.group(0) + \
             '\nprocess.stdout.write(JSON.stringify(FP.map(x=>({n:x.n,p:x.p,on:x.on||{},ir:x.ir,mic:x.mic||0,ty:x.ty||[0,2]})),null,1));'
        try:
            res = subprocess.run(['node', '-e', js], capture_output=True, text=True, check=True)
            os.makedirs(os.path.dirname(PRESETS), exist_ok=True)
            with open(PRESETS, 'w', encoding='utf-8') as f:
                f.write(res.stdout + '\n')
            print('wrote', os.path.relpath(PRESETS, os.path.dirname(ROOT)), '(%d presets)' % len(json.loads(res.stdout)))
        except (OSError, subprocess.CalledProcessError) as e:
            print('make_ui: could not write presets.json (needs node):', e, file=sys.stderr)


if __name__ == '__main__':
    main()
