// Runs a WebAssembly module + source map in headless Chrome with Chrome
// DevTools attached and prints the rendered DevTools Console output (including
// source-map-scopes-expanded inlined stack traces) to stdout.
//
// Usage:
//   node devtools_stack_runner.mjs <wasm-file> <map-file> <export1> [export2 ...]
//
// Environment variables:
//   NODE_PATH   - Directory containing `puppeteer` or `puppeteer-core`.
//   CHROME_PATH - Optional path to Chrome/Chromium executable (used when
//                 running with `puppeteer-core`, or to override Puppeteer's
//                 bundled Chrome).

import fs from 'node:fs';
import http from 'node:http';
import { createRequire } from 'node:module';
import path from 'node:path';

const [, , wasmPath, mapPath, ...exportNames] = process.argv;
if (!wasmPath || !mapPath || exportNames.length === 0) {
  console.error(
    'Usage: node devtools_stack_runner.mjs <wasm> <map> <export1> [export2 ...]',
  );
  process.exit(2);
}

const require = createRequire(import.meta.url);
let puppeteer;
let executablePath = process.env.CHROME_PATH;
try {
  puppeteer = require('puppeteer');
} catch {
  puppeteer = require('puppeteer-core');
  if (!executablePath) {
    for (const candidate of [
      '/usr/bin/google-chrome-stable',
      '/usr/bin/google-chrome',
      '/usr/bin/chromium',
      '/usr/bin/chromium-browser',
    ]) {
      if (fs.existsSync(candidate)) {
        executablePath = candidate;
        break;
      }
    }
  }
}

const mapBasename = path.basename(mapPath);
let resolveMapServed;
const mapServedPromise = new Promise((resolve) => {
  resolveMapServed = resolve;
});

const server = http.createServer((req, res) => {
  const urlPath = (req.url || '/').split('?')[0];
  if (urlPath === '/' || urlPath === '/test.html') {
    res.writeHead(200, { 'Content-Type': 'text/html' });
    res.end(`<!doctype html><html><body><script>
      window.runExports = async (exportNames) => {
        const imports = {
          env: {
            logError() {
              console.log(new Error('from-import'));
            },
          },
        };
        const { instance } = await WebAssembly.instantiateStreaming(
          fetch('/test.wasm'),
          imports,
        );
        for (const name of exportNames) {
          console.log('=== EXPORT ' + name + ' ===');
          try {
            instance.exports[name]();
          } catch (e) {
            console.log(e);
          }
        }
        console.log('=== DONE ===');
      };
    </script></body></html>`);
    return;
  }
  if (urlPath === '/test.wasm') {
    res.writeHead(200, { 'Content-Type': 'application/wasm' });
    fs.createReadStream(wasmPath).pipe(res);
    return;
  }
  if (urlPath === '/test.wasm.map' || urlPath === '/' + mapBasename) {
    res.writeHead(200, { 'Content-Type': 'application/json' });
    fs.createReadStream(mapPath).pipe(res);
    resolveMapServed();
    return;
  }
  if (urlPath === '/favicon.ico') {
    res.writeHead(204);
    res.end();
    return;
  }
  res.writeHead(404);
  res.end('not found');
});

await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
const { port } = server.address();
const baseUrl = `http://127.0.0.1:${port}`;

const launchOptions = {
  headless: true,
  pipe: false,
  args: [
    '--no-sandbox',
    '--disable-setuid-sandbox',
    '--disable-dev-shm-usage',
    '--disable-gpu',
    '--remote-debugging-port=0',
    '--remote-allow-origins=devtools://devtools',
  ],
};
if (executablePath) {
  launchOptions.executablePath = executablePath;
}

const browser = await puppeteer.launch(launchOptions);
try {
  const page = await browser.newPage();
  await page.goto(`${baseUrl}/test.html`, { waitUntil: 'load' });

  const cdp = await page.createCDPSession();
  const { targetInfo } = await cdp.send('Target.getTargetInfo');
  await cdp.detach();

  const debugHost = new URL(browser.wsEndpoint()).host;
  const devtoolsUrl =
    `devtools://devtools/bundled/devtools_app.html` +
    `?ws=${debugHost}/devtools/page/${targetInfo.targetId}&panel=console`;

  const devtoolsPage = await browser.newPage();
  await devtoolsPage.goto(devtoolsUrl, { waitUntil: 'domcontentloaded' });
  await devtoolsPage.waitForSelector('.console-view', { timeout: 15000 });

  // Poll a sentinel console.log until DevTools Console renders it, proving the
  // CDP WebSocket and Runtime domain are fully attached.
  const readyInterval = setInterval(() => {
    page.evaluate(() => console.log('__DEVTOOLS_READY__')).catch(() => {});
  }, 100);
  try {
    await devtoolsPage.waitForFunction(
      () =>
        [...document.querySelectorAll('.console-message-wrapper')].some((el) =>
          el.textContent.includes('__DEVTOOLS_READY__'),
        ),
      { timeout: 15000 },
    );
  } finally {
    clearInterval(readyInterval);
  }

  await page.evaluate((names) => window.runExports(names), exportNames);

  // Wait for DevTools to fetch the source map and finish rewriting all stack
  // traces so no raw Wasm frames remain. On timeout, proceed and print whatever
  // DevTools rendered so FileCheck reports the exact discrepancy.
  try {
    let mapTimer;
    try {
      await Promise.race([
        mapServedPromise,
        new Promise((_, reject) => {
          mapTimer = setTimeout(
            () => reject(new Error('source map was not requested')),
            15000,
          );
        }),
      ]);
    } finally {
      clearTimeout(mapTimer);
    }
    await devtoolsPage.waitForFunction(
      (expectedTraces) => {
        function deepText(node) {
          if (!node) return '';
          if (node.nodeType === Node.TEXT_NODE) return node.textContent;
          if (node.tagName === 'STYLE' || node.tagName === 'SCRIPT') return '';
          let out = '';
          if (node.shadowRoot) out += deepText(node.shadowRoot);
          for (const child of node.childNodes) out += deepText(child);
          if (
            node.tagName === 'TR' ||
            node.tagName === 'BR' ||
            node.tagName === 'DIV'
          ) {
            out += '\n';
          }
          return out;
        }
        const msgs = [
          ...document.querySelectorAll('.console-message-wrapper'),
        ].map(deepText);
        if (!msgs.some((m) => m.includes('=== DONE ==='))) {
          return false;
        }
        const traceMsgs = msgs.filter((m) => /\n\s+at\s+/.test(m));
        if (traceMsgs.length < expectedTraces) {
          return false;
        }
        return !traceMsgs.some(
          (m) => m.includes('test.wasm:') || m.includes('wasm-function['),
        );
      },
      { timeout: 15000 },
      exportNames.length,
    );
  } catch (e) {
    console.error('[devtools_stack_runner warning]', e.message);
  }

  const lines = await devtoolsPage.evaluate(() => {
    function deepText(node) {
      if (!node) return '';
      if (node.nodeType === Node.TEXT_NODE) return node.textContent;
      if (node.tagName === 'STYLE' || node.tagName === 'SCRIPT') return '';
      let out = '';
      if (node.shadowRoot) out += deepText(node.shadowRoot);
      for (const child of node.childNodes) out += deepText(child);
      if (
        node.tagName === 'TR' ||
        node.tagName === 'BR' ||
        node.tagName === 'DIV'
      ) {
        out += '\n';
      }
      return out;
    }
    const result = [];
    let started = false;
    for (const el of document.querySelectorAll('.console-message-wrapper')) {
      for (const rawLine of deepText(el).split('\n')) {
        const line = rawLine.trimEnd();
        if (!line.trim() || line.includes('__DEVTOOLS_READY__')) {
          continue;
        }
        if (line.includes('=== EXPORT ')) {
          started = true;
        }
        if (started) {
          result.push(line);
        }
      }
    }
    return result;
  });

  for (const line of lines) {
    console.log(line);
  }
} finally {
  await browser.close();
  server.closeAllConnections?.();
  server.close();
}
