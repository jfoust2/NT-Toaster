# SPDX-License-Identifier: GPL-3.0-or-later
"""Assemble the whole web site in web/public/: the text pages from pages/*.md at the top, and the browser Switcher
(the built dist/: build.py, pack.py, media.py) under switcher/.

    python site.py              then from web/:  npx wrangler deploy   (videotoaster.app)

pages/index.md becomes the home page, pages/NAME.md becomes NAME/index.html (so its address is /NAME/). A page starts
with 'title:' and 'description:' lines, then Markdown: # headings, paragraphs, - lists, 1. numbered lists, **bold**, *italic*, `code`,
[links](url), ![pictures](url); a line starting with < is HTML and passes through as it is. Write links as on the home
page (switcher/, download/, img/...): on the other pages they are made relative to the top for you.
pages/page.html is the frame around every page, pages/pages.css its look, pages/img/ its pictures."""
import hashlib, html, os, re, shutil

HERE = os.path.dirname(os.path.abspath(__file__))
PAGES = os.path.join(HERE, 'pages')
DIST = os.path.join(HERE, 'dist')
OUT = os.path.join(HERE, 'public')

def inline(s, root):
    out, pos = [], 0
    for m in re.finditer(r'`([^`]+)`', s):                      # code spans are left alone
        out.append(inline_text(s[pos:m.start()], root)); out.append('<code>%s</code>' % html.escape(m.group(1))); pos = m.end()
    out.append(inline_text(s[pos:], root))
    return ''.join(out)

def fix(url, root):
    """A link written from the top of the site, made to work from a page `root` levels down."""
    return url if re.match(r'[a-z]+:|/|#', url) else root + url

def inline_text(s, root):
    s = html.escape(s, quote=False)
    s = re.sub(r'!\[([^\]]*)\]\(([^)\s]+)\)', lambda m: '<img src="%s" alt="%s">' % (fix(m.group(2), root), m.group(1).replace('"', '&quot;')), s)
    s = re.sub(r'\[([^\]]+)\]\(([^)\s]+)\)', lambda m: '<a href="%s">%s</a>' % (fix(m.group(2), root), m.group(1)), s)
    s = re.sub(r'\*\*(.+?)\*\*', r'<b>\1</b>', s)
    s = re.sub(r'(?<![*\w])\*(?!\s)(.+?)(?<!\s)\*(?![*\w])', r'<i>\1</i>', s)
    return s

def markdown(text, root):
    out, para, items, tag = [], [], None, 'ul'
    def flush():
        nonlocal para, items
        if para: out.append('<p>%s</p>' % inline(' '.join(para), root)); para = []
        if items is not None: out.append('<%s>\n%s\n</%s>' % (tag, '\n'.join('<li>%s</li>' % inline(' '.join(i), root) for i in items), tag)); items = None
    for line in text.splitlines():
        t = line.strip()
        if not t: flush(); continue
        if t.startswith('<'):
            flush(); out.append(re.sub(r'(href|src)="([^"]+)"', lambda m: '%s="%s"' % (m.group(1), fix(m.group(2), root)), t)); continue
        h = re.match(r'(#{1,3})\s+(.*)', t)
        if h:
            flush(); n = len(h.group(1)); out.append('<h%d>%s</h%d>' % (n, inline(h.group(2), root), n)); continue
        li = re.match(r'([-*]|\d+\.)\s+', t)                     # - or * a list, 1. 2. ... a numbered list
        if li:
            kind = 'ul' if li.group(1) in ('-', '*') else 'ol'
            if para or (items is not None and kind != tag): flush()
            if items is None: items, tag = [], kind
            items.append([t[li.end():].strip()]); continue
        if items is not None and line.startswith('  '): items[-1].append(t); continue
        if items is not None: flush()
        para.append(t)
    flush()
    return '\n'.join(out)

def main():
    os.makedirs(OUT, exist_ok=True)                             # emptied, not removed: a local test server may be running in it
    for f in os.listdir(OUT):
        p = os.path.join(OUT, f)
        shutil.rmtree(p) if os.path.isdir(p) else os.remove(p)
    # the Switcher as built, with the site's icon in place of its blank one
    shutil.copytree(DIST, os.path.join(OUT, 'switcher'), ignore=shutil.ignore_patterns('_headers', '.htaccess'))
    sw = os.path.join(OUT, 'switcher', 'index.html'); s = open(sw, encoding='utf-8').read()
    s = s.replace('<link rel="icon" href="data:,">', '<link rel="icon" type="image/png" href="../img/favicon.png">\n<link rel="apple-touch-icon" href="../img/apple-touch-icon.png">')
    open(sw, 'w', encoding='utf-8', newline='\n').write(s)
    shutil.copytree(os.path.join(PAGES, 'img'), os.path.join(OUT, 'img'))
    # the Apache rules (for an Apache host, as the retired terak.net copy was) cover the whole site; Cloudflare skips them (.assetsignore) and uses _headers instead
    shutil.copy(os.path.join(DIST, '.htaccess'), OUT)
    open(os.path.join(OUT, '.assetsignore'), 'w', newline='\n').write('.htaccess\n.assetsignore\n')
    shutil.copy(os.path.join(PAGES, 'pages.css'), OUT)
    css = hashlib.sha1(open(os.path.join(PAGES, 'pages.css'), 'rb').read()).hexdigest()[:10]
    frame = open(os.path.join(PAGES, 'page.html'), encoding='utf-8').read()
    for fn in sorted(os.listdir(PAGES)):
        if not fn.endswith('.md'): continue
        name = fn[:-3]
        meta, body = {}, open(os.path.join(PAGES, fn), encoding='utf-8').read()
        while True:                                             # the title: and description: lines at the top
            m = re.match(r'(title|description):\s*(.*)\n', body)
            if not m: break
            meta[m.group(1)] = m.group(2).strip(); body = body[m.end():]
        root = '' if name == 'index' else '../'
        page = (frame.replace('{title}', html.escape(meta.get('title', 'NT-Toaster')))
                     .replace('{description}', html.escape(meta.get('description', '')))
                     .replace('{css}', css).replace('{root}', root).replace('{content}', markdown(body, root)))
        dst = os.path.join(OUT, 'index.html') if name == 'index' else os.path.join(OUT, name, 'index.html')
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        open(dst, 'w', encoding='utf-8', newline='\n').write(page)
        print('page', os.path.relpath(dst, OUT))
    # caching on Cloudflare (_headers; other hosts ignore it). Cloudflare joins the headers of every rule that matches,
    # so each folder rule detaches (!) the site-wide one; the lists (index.json) change in place and keep a short time,
    # while the files they name carry a hash in their address and are kept for a year
    hdr = '/*\n  Cache-Control: public, max-age=3600\n'
    for d in ('scripts', 'assets', 'media'):
        hdr += '/switcher/%s/*\n  ! Cache-Control\n  Cache-Control: public, max-age=31536000, immutable\n' % d
        if d == 'media': hdr += '  Access-Control-Allow-Origin: *\n'
        hdr += '/switcher/%s/index.json\n  ! Cache-Control\n  Cache-Control: public, max-age=300\n' % d
    open(os.path.join(OUT, '_headers'), 'w', newline='\n').write(hdr)
    n = sum(len(f) for _, _, f in os.walk(OUT)); size = sum(os.path.getsize(os.path.join(r, x)) for r, _, f in os.walk(OUT) for x in f)
    print('%d files, %.1f MB in %s' % (n, size / 1e6, OUT))

if __name__ == '__main__':
    main()
