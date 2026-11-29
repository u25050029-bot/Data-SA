// Turns the website's open card (#card) into plain blocks the desktop app draws (app_webcard.cpp).
// Runs inside the page. Keep it in step with the card classes in the website's patches.
window.__cardBlocks = function () {
  const T = e => (e ? e.textContent.replace(/ /g, ' ').replace(/\s+/g, ' ').trim() : '');
  const hex = s => {
    if (!s) return '';
    if (/var\(--muted\)/.test(s)) return 'muted';
    if (/var\(--accent\)/.test(s)) return 'accent';
    if (/var\(--ink\)/.test(s)) return 'ink';
    const m = /rgba?\((\d+),\s*(\d+),\s*(\d+)/.exec(s);
    if (m) return '#' + [m[1], m[2], m[3]].map(x => (+x).toString(16).padStart(2, '0')).join('');
    const h = /#[0-9a-fA-F]{6}/.exec(s);
    return h ? h[0].toLowerCase() : '';
  };
  const bg = e => hex(e && (e.style.background || e.style.backgroundColor || e.style.getPropertyValue('--c')));
  const spark = svg => {
    const p = svg.querySelector('path');
    if (!p) return null;
    const vb = (svg.getAttribute('viewBox') || '0 0 250 46').split(/\s+/).map(Number);
    const pts = [];
    const re = /([ML])\s*(-?[\d.]+)\s+(-?[\d.]+)/g;
    let m;
    while ((m = re.exec(p.getAttribute('d')))) pts.push([m[1] === 'M' ? 1 : 0, +(+m[2] / vb[2]).toFixed(4), +(+m[3] / vb[3]).toFixed(4)]);
    const tx = [...svg.querySelectorAll('text')].map(T);
    return { pts, a: tx[0] || '', b: tx[1] || '' };
  };
  const dd = d => {
    const o = {};
    const n = d.querySelector(':scope > span.n');
    const svg = d.querySelector('svg');
    if (svg) o.spark = spark(svg);
    const bar = d.querySelector('i.u8bar');
    if (bar) o.p = parseFloat(bar.style.getPropertyValue('--p'));
    const a = d.querySelector('a[href]');
    if (a && a.href.startsWith('http')) { o.href = a.href; o.ht = T(a); }
    const c = d.cloneNode(true);
    c.querySelectorAll('span.n, svg').forEach(x => x.remove());
    o.v = T(c);
    if (n) o.n = T(n);
    return o;
  };
  const dl = e => {
    const rows = [];
    let cur = null;
    for (const c of e.children) {
      if (c.tagName === 'DT') {
        cur = { k: T(c) };
        const ti = c.getAttribute('title') || '';
        if (/Colour the map/.test(ti)) cur.kc = 'muni';
        else if (/Rank wards/.test(ti)) cur.kc = 'ward';
        if (c.dataset.u28 && c.dataset.u28 !== '-1') cur.def = +c.dataset.u28;
        rows.push(cur);
      } else if (c.tagName === 'DD' && cur) {
        Object.assign(cur, dd(c));
        const ti = c.getAttribute('title') || '';
        if (!cur.kc && /Rank wards/.test(ti)) cur.kc = 'ward';
      }
    }
    return { t: 'dl', rows };
  };
  const bars = e => ({ t: 'bars', rows: [...e.querySelectorAll(':scope > .r2b')].map(r => {
    const i = r.querySelector('.bar i');
    return { nm: T(r.querySelector('.nm')), w: i ? parseFloat(i.style.width) || 0 : 0, c: bg(i), v: T(r.querySelector('.v')), ti: r.getAttribute('title') || '' };
  }) });
  const news = e => {
    const li = ol => ol ? [...ol.querySelectorAll(':scope > li')].map(l => { const a = l.querySelector('a'); return { title: T(a), url: a ? a.href : '', s: T(l.querySelector('small')) }; }) : [];
    const det = e.querySelector('details');
    return { t: 'news', h: T(e.querySelector('.u6h')), items: li(e.querySelector(':scope > ol')), more: det ? li(det.querySelector('ol')) : [], ms: det ? T(det.querySelector('summary')) : '' };
  };
  const walk = (el, out) => {
    for (const c of el.children) {
      const cl = c.classList;
      if (c.tagName === 'BUTTON' && (cl.contains('x') || cl.contains('grab'))) continue;
      if (c.tagName === 'SCRIPT' || c.tagName === 'STYLE') continue;
      if (getComputedStyle(c).display === 'none' && c.tagName !== 'DETAILS') continue;
      if (cl.contains('top')) {
        const tag = c.querySelector('.ytag');
        const kind = c.querySelector('.kind');
        const k2 = kind ? kind.cloneNode(true) : null;
        if (k2) k2.querySelectorAll('.ytag').forEach(x => x.remove());
        out.push({ t: 'top', tag: T(tag), tagc: bg(tag), kind: T(k2), h: T(c.querySelector('h2')), sub: T(c.querySelector('.sub')), vint: T(c.querySelector('.vint')) });
      } else if (cl.contains('fnstrip')) {
        out.push({ t: 'fn', fns: [...c.querySelectorAll('button[data-fn]')].map(b => ({ code: T(b.querySelector('b')), fn: b.dataset.fn, l: T(b).replace(T(b.querySelector('b')), '').trim(), more: b.classList.contains('u29x') })) });
      } else if (cl.contains('u6m')) {
        const h = c.querySelector('.u6h');
        const hs = h && h.querySelector('.u20s');
        const h2 = h ? h.cloneNode(true) : null;
        if (h2) h2.querySelectorAll('.u20s').forEach(x => x.remove());
        const d = c.querySelector('dl');
        out.push({ t: 'num', h: T(h2), hs: T(hs), rows: d ? dl(d).rows : [], hint: T(c.querySelector('.u9hint')) });
      } else if (cl.contains('u39n')) out.push(news(c));
      else if (cl.contains('hero')) {
        const big = c.querySelector('.big');
        out.push({ t: 'hero', big: T(big), sw: bg(c.querySelector('.sw')), fs: big ? parseFloat(big.style.fontSize) || 0 : 0, status: T(c.querySelector('.status')) });
      } else if (cl.contains('seats')) {
        const l = c.querySelector('.lbl');
        out.push({ t: 'seats', lbl: l ? [...l.children].map(T) : [], parts: [...c.querySelectorAll('.bar b')].map(b => ({ w: parseFloat(b.style.width) || 0, c: bg(b), ti: b.getAttribute('title') || '' })) });
      } else if (cl.contains('mini')) {
        const items = [];
        let cur = null;
        for (const x of c.children) {
          if (x.tagName === 'I') { cur = { c: bg(x) }; items.push(cur); } else if (cur && x.classList.contains('n')) cur.n = T(x); else if (cur) cur.nm = T(x);
        }
        out.push({ t: 'mini', items });
      } else if (c.tagName === 'DL') out.push(dl(c));
      else if (c.tagName === 'DETAILS') {
        const s = c.querySelector(':scope > summary');
        const inner = [];
        const body = document.createElement('div');
        for (const x of c.children) if (x !== s) body.appendChild(x.cloneNode(true));
        document.body.appendChild(body);
        walk(body, inner);
        body.remove();
        out.push({ t: 'details', s: T(s), sb: T(s && s.querySelector('b')), cls: c.className, blocks: inner });
      } else if (cl.contains('r2bars')) out.push(bars(c));
      else if (cl.contains('kick') || cl.contains('u6h')) out.push({ t: 'kick', text: T(c) });
      else if (cl.contains('note') || cl.contains('u9hint')) out.push({ t: 'note', text: T(c) });
      else if (cl.contains('src')) out.push({ t: 'src', text: T(c) });
      else if (cl.contains('warn')) out.push({ t: 'warn', text: T(c) });
      else if (cl.contains('acts')) out.push({ t: 'acts', items: [...c.querySelectorAll('button')].map(b => ({ act: b.dataset.act || b.dataset.an || '', l: T(b) })) });
      else if (c.tagName === 'DIV' || c.tagName === 'SECTION') {
        if (c.children.length) walk(c, out);
        else if (T(c)) out.push({ t: 'note', text: T(c) });
      } else if (T(c)) out.push({ t: 'note', text: T(c) });
    }
  };
  const out = [];
  const card = document.querySelector('#card');
  if (card && !card.hidden) walk(card, out);
  return out;
};
