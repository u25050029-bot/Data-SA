// Opens every municipality and ward card on a local copy of the website and saves them as blocks
// for the desktop app: node extract.js http://localhost:8811/index.html out.json [limit]
// The page must expose window.__ev (eval inside the map script); see README.md.
const { chromium } = require('playwright');
const fs = require('fs');
const path = require('path');
(async () => {
  const [url, out, lim] = process.argv.slice(2);
  const b = await chromium.launch({ args: ['--use-gl=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
  const p = await b.newPage({ viewport: { width: 1400, height: 900 }, reducedMotion: 'reduce' });
  await p.goto(url, { waitUntil: 'load' });
  await p.waitForTimeout(5000);
  await p.addScriptTag({ path: path.join(__dirname, 'serialize.js') });
  // the map itself is not needed: stop deck.gl drawing (software GL makes every frame slow)
  await p.evaluate(() => __ev(`try{ deckgl.setProps({layers:[]}); deckgl.redraw=()=>{}; }catch(e){}`)).catch(() => {});
  // load everything the cards read once, so each card is complete on first draw
  await p.evaluate(() => __ev(`Promise.all([need('wards.json'), typeof loadWsoc==='function'&&loadWsoc(), typeof loadWpop==='function'&&loadWpop(), typeof loadWcl==='function'&&loadWcl(), typeof wvalL==='function'&&(wvalL(),LZA.wval)].filter(Boolean))`).catch(() => {}));
  await p.waitForTimeout(4000);
  const ids = await p.evaluate(() => __ev(`({m:D.base.features.filter(f=>f.properties.c).map(f=>f.properties.c), w:D.wards.features.map(f=>f.properties.id)})`));
  const n = lim ? +lim : 1e9;
  const res = { built: new Date().toISOString().slice(0, 10), munis: {}, wards: {} };
  const settle = async () => {
    // the card's observers add sections on short timers; wait until it stops changing
    let last = '', same = 0;
    for (let i = 0; i < 40 && same < 2; i++) {
      await p.waitForTimeout(90);
      const h = await p.evaluate(() => { const c = document.querySelector('#card'); return c ? c.innerHTML.length + ':' + c.childElementCount : ''; });
      same = h === last ? same + 1 : 0;
      last = h;
    }
  };
  let k = 0;
  const t0 = Date.now();
  for (const c of ids.m.slice(0, n)) {
    await p.evaluate(c => __ev(`(()=>{ const f=D.base.features.find(f=>f.properties.c==='${c}'); let x=0,y=0; const r=f.geometry.type==='Polygon'?f.geometry.coordinates[0]:f.geometry.coordinates[0][0]; r.forEach(q=>{x+=q[0];y+=q[1];}); show('munis',f,{coordinate:[x/r.length,y/r.length]}); })()`), c);
    await settle();
    res.munis[c] = await p.evaluate(() => window.__cardBlocks());
    if (++k % 20 === 0) console.log('munis', k);
  }
  k = 0;
  for (const w of ids.w.slice(0, n)) {
    await p.evaluate(w => __ev(`(()=>{ const f=D.wards.features.find(f=>f.properties.id==${JSON.stringify(w)}); show('wards',f,{coordinate:f.properties.lp}); })()`), w);
    await settle();
    res.wards[w] = await p.evaluate(() => window.__cardBlocks());
    if (++k % 200 === 0) { console.log('wards', k); fs.writeFileSync(out, JSON.stringify(res)); }
  }
  fs.writeFileSync(out, JSON.stringify(res));
  console.log('ms per card', Math.round((Date.now() - t0) / (Object.keys(res.munis).length + Object.keys(res.wards).length)));
  console.log('done', Object.keys(res.munis).length, Object.keys(res.wards).length);
  await b.close();
})();
