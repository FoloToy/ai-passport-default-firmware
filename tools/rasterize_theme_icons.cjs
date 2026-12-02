/* Rasterize the editable SVG masks for the 240x320 display. */
const fs = require('fs');
const path = require('path');
const sharp = require('sharp');
const dir = path.resolve(__dirname, '../assets/themes/v062/icons');
(async () => {
  if (process.argv[2] === '--palette') {
    await sharp(process.argv[3]).png({palette: true, colours: Number(process.argv[5]),
      dither: 0, effort: 10}).toFile(process.argv[4]);
    return;
  }
  for (const name of fs.readdirSync(dir).filter(n => n.endsWith('.svg'))) {
    const size = name === 'star.svg' ? 12 : 36;
    await sharp(path.join(dir, name), {density: 288}).resize(size, size)
      .png().toFile(path.join(dir, name.replace('.svg','.png')));
  }
})();
