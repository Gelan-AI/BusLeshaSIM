"""Compile a single HTML file that can be opened locally without a server."""
from base64 import b64encode
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]


def read(path):
    return (ROOT / path).read_text(encoding='utf-8')


def encoded(path):
    return b64encode((ROOT / path).read_bytes()).decode('ascii')


def pack(destination):
    html = read('index.html')
    css = re.sub(r'url\((assets/[^)]+)\)',
                 lambda part: 'url(data:font/woff2;base64,' + encoded(part[1]) + ')',
                 read('style.css'))
    html = html.replace('<link rel="stylesheet" href="style.css">', '<style>\n' + css + '\n</style>')
    modules = {
        specifier: encoded(path) for specifier, path in [
            ('./assets/three.module.min.js', 'assets/three.module.min.js'),
            ('./map.js', 'map.js'), ('./simulation.js', 'simulation.js'),
            ('./world.js', 'world.js'), ('./app.js', 'app.js'),
        ]
    }
    assets = {
        'assets/' + name: 'data:' + mime + ';base64,' + encoded('assets/' + name)
        for mime, names in [
            ('application/json', ['routes.json', 'overview.json', 'world.json']),
            ('image/webp', ['liaz.webp', 'volga.webp', 'paz.webp']),
        ] for name in names
    }
    script = f'''
const modules = {json.dumps(modules, separators=(',', ':'))};
const resources = {json.dumps(assets, separators=(',', ':'))};
const urls = {{}};
for (const [module, base64] of Object.entries(modules)) {{
  const bytes = Uint8Array.from(atob(base64), c => c.charCodeAt(0));
  let source = new TextDecoder().decode(bytes);
  for (const [specifier, url] of Object.entries(urls)) {{
    source = source.replaceAll("'" + specifier + "'", "'" + url + "'");
  }}
  if (module === './app.js') {{
    source = 'const offlineAssets = ' + JSON.stringify(resources) + ';\\n' + source;
    source = source.replace("fetch(url)", "fetch(offlineAssets[url])");
    source = source.replace("'assets/'+bus.photo+'.webp'", "offlineAssets['assets/'+bus.photo+'.webp']");
  }}
  urls[module] = URL.createObjectURL(new Blob([source], {{ type: 'text/javascript' }}));
}}
import(urls['./app.js']);
'''
    html = html.replace('<script type="module" src="app.js"></script>', '<script type="module">' + script + '</script>')
    html = html.replace('<a class="brand" href="./"', '<a class="brand" href="#"')
    licenses = '\n'.join(read(path) for path in ('assets/three.LICENSE', 'assets/golos.OFL.txt'))
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_text(html + '\n<!--\n' + licenses.replace('--', '—') + '\n-->\n', encoding='utf-8')


if __name__ == '__main__':
    pack(Path(sys.argv[1]))
