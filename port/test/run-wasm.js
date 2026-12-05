// Captures frames from the web build with Playwright and Chromium.
//
//   node test/run-wasm.js <url of test/harness.html> <jobs.json>
//
// jobs.json: [{hack, seed, width, height, frames, settings, image, out}];
// writes <out>-NNNN.png for each frame.  Prints JSON lines with results.
const fs = require('fs');
const { chromium } = require('playwright');

(async () => {
  const [url, jobsFile] = process.argv.slice(2);
  const jobs = JSON.parse(fs.readFileSync(jobsFile, 'utf8'));
  const browser = await chromium.launch({
    args: ['--use-angle=swiftshader', '--enable-unsafe-swiftshader',
           '--ignore-gpu-blocklist'],
  });
  let failed = 0;
  for (const job of jobs) {
    const page = await browser.newPage();
    const log = [];
    page.on('console', (m) => log.push(m.type() + ': ' + m.text()));
    page.on('pageerror', (e) => log.push('pageerror: ' + e.message));
    try {
      await page.goto(url);
      const shots = await Promise.race([
        page.evaluate((t) => window.run(t), job),
        new Promise((_, no) => setTimeout(() => no(new Error('timeout')),
                                          job.timeout || 60000)),
      ]);
      for (const s of shots) {
        const file = `${job.out}-${String(s.frame).padStart(4, '0')}.png`;
        fs.writeFileSync(file, Buffer.from(s.png.split(',')[1], 'base64'));
      }
      console.log(JSON.stringify({ hack: job.hack, ok: true, log }));
    } catch (e) {
      failed++;
      console.log(JSON.stringify({ hack: job.hack, ok: false,
                                   error: String(e), log }));
    }
    await page.close();
  }
  await browser.close();
  process.exit(failed ? 1 : 0);
})();
