// The LAN bridge owns this worker. Only local command-line settings enter it.
'use strict';
const { chromium } = require('playwright');
const fs = require('node:fs/promises');
const path = require('node:path');
const readline = require('node:readline');
const crypto = require('node:crypto');
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
let browser;
const pick = items => items[crypto.randomInt(items.length)];

async function launch(chrome) {
  if (browser && browser.isConnected()) return;
  if (chrome) { browser = await chromium.launch({executablePath:chrome}); return; }
  // Use installed Chrome/Edge when Playwright's bundled Chromium is absent.
  let error;
  for (const options of [{}, {channel:'chrome'}, {channel:'msedge'}]) {
    try { browser = await chromium.launch(options); return; }
    catch (e) { error = e; }
  }
  throw Error('Chromium unavailable. Run npx --prefix tools playwright install chromium or pass --chrome. '+error.message);
}

async function findArt(page, options, mayNavigate) {
  const until = Date.now() + 12000;
  let links = [];
  do {
    const choices = [];
    for (const frame of page.frames()) {
      if (frame.isDetached()) continue;
      const elements = frame.locator(options.selector);
      const indices = await elements.evaluateAll(nodes => nodes.map((node,i)=>{
        const rect=node.getBoundingClientRect(), style=getComputedStyle(node);
        return style.visibility==='visible' && rect.width>=32 && rect.height>=32 ? i : -1;
      }).filter(i=>i>=0)).catch(()=>[]);
      for (const i of indices) choices.push({element:elements.nth(i),frame});
    }
    if (choices.length) {
      const chosen = pick(choices);
      await chosen.element.scrollIntoViewIfNeeded({timeout:3500});
      return {...chosen, count:choices.length};
    }
    if (mayNavigate) {
      links=await page.locator('a[href]').evaluateAll(nodes => nodes
        .filter(a=>a.origin===location.origin && a.href.split('#')[0]!==location.href.split('#')[0] &&
          (a.querySelector('img,picture,video,canvas') || /\/(sketch|artwork|piece|doodle)s?\//i.test(a.pathname)))
        .map(a=>a.href)).catch(()=>[]);
      if(links.length) {
        await page.goto(pick(links),{waitUntil:'domcontentloaded',timeout:22000});
        return findArt(page,options,false);
      }
    }
    await sleep(350);
  } while (Date.now() < until);
  throw Error('No artwork matched '+options.selector+'. Set --page to an artwork URL or --selector to its tile.');
}

function isArtistHome(options) {
  const url = new URL(options.url);
  return /^(www\.)?immanencepure\.xyz$/i.test(url.hostname) && url.pathname === '/' &&
    !url.search && !url.hash && !options.grid && !options.explicitSelector && options.selector === 'canvas';
}

async function openRandomPiece(page) {
  const grid = page.getByRole('img', {name:/^Every art piece, running live, in an endless grid[.!]?$/i});
  const code = page.locator('#card-code');
  await grid.waitFor({state:'visible', timeout:12000});
  // Some points are gutters or covered by navigation. Sample only visible grid
  // pixels and confirm a card opened before following the code/preview control.
  for (let attempt = 0; attempt < 10; attempt++) {
    const point = await grid.evaluate(node => {
      const r = node.getBoundingClientRect();
      const left = Math.max(0, r.left), right = Math.min(innerWidth, r.right);
      const top = Math.max(0, r.top), bottom = Math.min(innerHeight, r.bottom);
      if (right <= left || bottom <= top) return null;
      for (let i = 0; i < 20; i++) {
        const x = left + Math.random() * (right - left), y = top + Math.random() * (bottom - top);
        if (node.contains(document.elementFromPoint(x, y))) return {x,y};
      }
      return null;
    });
    if (point) {
      await page.mouse.click(point.x, point.y);
      if (await code.waitFor({state:'visible', timeout:650}).then(()=>true, ()=>false)) break;
    }
    await sleep(100);
  }
  if (!await code.isVisible()) throw Error('No Immanence Pure piece card opened from the visible grid.');
  await code.click({timeout:3500});
  const dialog = page.getByRole('dialog', {name:/^Code for /i});
  const element = dialog.getByRole('img', {name:'Live preview of the selected piece', exact:true});
  await element.waitFor({state:'visible',timeout:6000});
  await element.scrollIntoViewIfNeeded({timeout:3500});
  return {element,frame:page.mainFrame(),count:1,singlePiece:true};
}

async function capture(options) {
  await launch(options.chrome);
  const artistHome = isArtistHome(options);
  // The artist's preview can be displayed at half its canvas backing size.
  const context=await browser.newContext({viewport:{width:880,height:720},deviceScaleFactor:artistHome?2:1});
  try {
    const page=await context.newPage();
    const response=await page.goto(options.url,{waitUntil:'domcontentloaded',timeout:22000});
    if(response && !response.ok())throw Error('Gallery returned HTTP '+response.status());
    const {element,frame,count,singlePiece=false}=artistHome
      ? await openRandomPiece(page) : await findArt(page,options,true);
    await page.mouse.move(1,1);
    // Hide gallery chrome before taking a compositor screenshot. This also
    // works for WebGL back buffers and canvases that contain cross-origin art.
    for(const f of page.frames()){
      await f.addStyleTag({content:[
        singlePiece ? 'nav,header,.cookie-banner,.cookie-consent' :
          'nav,header,[role=dialog],dialog,.cookie-banner,.cookie-consent',
        ...options.hide
      ].join(',')+' { visibility:hidden !important; }'}).catch(()=>{});
    }
    await sleep(550);
    const area=await element.boundingBox({timeout:3500});
    if(!area || area.height<1 || area.width<1)throw Error('Artwork disappeared before capture');
    // Screenshot at display resolution downstream. Cap the captured surface
    // to the visible viewport so a very large infinite canvas is affordable.
    const left=Math.max(0,area.x),top=Math.max(0,area.y);
    const w=Math.min(880,area.x+area.width)-left,h=Math.min(720,area.y+area.height)-top;
    if(w<24 || h<24)throw Error('Artwork is clipped; try a direct artwork URL');
    const clip={x:left,y:top,width:w,height:h};
    const start=performance.now(); let last=start;
    for(let i=0;i<options.frames;i++){
      await sleep(Math.max(0,start+i*1000/options.fps-performance.now()));
      last=performance.now();
      const bytes=await page.screenshot({clip,timeout:5000,animations:'allow',scale:singlePiece?'device':'css'});
      await fs.writeFile(path.join(options.directory,i+'.png'),bytes);
    }
    return {page:frame.url(),count,singlePiece,period:Math.max(33,Math.min(2000,Math.round((last-start)/(options.frames-1))))};
  } finally {await context.close().catch(()=>{});}
}

(async()=>{
  const requests=readline.createInterface({input:process.stdin,crlfDelay:Infinity});
  try {
    for await(const line of requests) {
      try {const result=await capture(JSON.parse(line));process.stdout.write(JSON.stringify(result)+'\n');}
      catch(error){process.stdout.write(JSON.stringify({error:String(error.message).split('\n')[0]})+'\n');}
    }
  } finally {if(browser)await browser.close();}
})().catch(error=>{console.error(error.message);process.exitCode=1;});
