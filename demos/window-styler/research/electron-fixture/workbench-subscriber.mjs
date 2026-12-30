// Finite observation in the throwaway Electron process. Never included in
// the delivered host. The title is measured only after composition.
import {writeFileSync} from 'node:fs';
import {join} from 'node:path';

export function subscribe(win, geometry, dir, log, fail) {
  const id = win.id, contents = win.webContents;
  let count = 0, previous = 0, broken = false;
  const seen = new Set();
  function sample(image) {
    try {
      if (image.isEmpty()) throw Error('Empty frame');
      const {width,height} = image.getSize();
      const pixels = image.toBitmap();
      if (pixels.length !== 4*width*height) throw Error('Unexpected bitmap scale');
      const index = (Math.floor(height*0.96)*width+Math.floor(width/2))*4;
      const phase = Math.round(pixels[index+2]/20), tick = Math.round(pixels[index+1]/20);
      const near = (x,y) => Math.abs(x-y) < 4;
      if (!near(pixels[index],207) || phase < 1 || phase > 9 || tick < 1 || tick > 10 ||
          !near(pixels[index+2],phase*20) || !near(pixels[index+1],tick*20)) {
        if (count) throw Error('Frame lost its marker');
        return; // The sample preceding the first swatch is outside the trace.
      }
      const scale = width/geometry.width;
      const rows = Math.round(geometry.title*height/geometry.height);
      const lights = [0,0,0], sums = [0,0,0];
      let original = 0;
      for (let i = 0; i < rows*width*4; i+=4) {
        const b = pixels[i], g = pixels[i+1], r = pixels[i+2];
        let role;
        if (near(b,87) && near(g,95) && near(r,255)) role = 0;
        else if (near(b,46) && near(g,188) && near(r,254)) role = 1;
        else if (near(b,64) && near(g,200) && near(r,40)) role = 2;
        else {
          if (near(b,209) && near(g,17) && near(r,235)) ++original;
          continue;
        }
        ++lights[role];
        sums[role] += (i/4)%width + 0.5;
      }
      const centers = sums.map((total,i) => lights[i] ? +(total/lights[i]/scale).toFixed(2) : null);
      const valid = phase === 8 ? original > 200*scale*scale && lights.every(n => !n) :
        original === 0 && lights.every((n,i) => n >= 60*scale*scale && n < 150*scale*scale &&
          Math.abs(centers[i] - (10+i*20)) <= 1);
      const serial = phase*100+tick;
      if (serial < previous) throw Error('Out of order frame');
      previous = serial;
      log('frame',{id,seq:++count,phase,tick,lights,centers,original,valid});
      if (!seen.has(phase) || (!valid && !broken)) {
        const title = image.crop({x:0,y:0,width,height:rows});
        writeFileSync(join(dir,'title-'+phase+(!valid && seen.has(phase) ? '-failure' : '')+'.png'),title.toPNG());
      }
      seen.add(phase);
      if (!valid) broken = true;
    } catch (error) { fail(error); }
  }
  contents.beginFrameSubscription(false,sample);
  return () => {
    contents.endFrameSubscription();
    log('trace',{id,count,broken,stages:[...seen]});
  };
}
