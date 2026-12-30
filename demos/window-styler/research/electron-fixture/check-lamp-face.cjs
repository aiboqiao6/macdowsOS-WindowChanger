// Synthetic local pages only. Read CSS and the pixels of a single lamp.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
module.exports = async function checkFace(wc, point, role, output, layout) {
    const wait = () => new Promise(resolve => setTimeout(resolve, 44));
    const input = type => wc.sendInputEvent({...point, type});
    async function face(disable) {
        return wc.executeJavaScript(`(() => {
            const cell=document.elementFromPoint(${point.x},${point.y}).closest('[data-cmd],[data-key]');
            const icon=cell.querySelector('i');
            const lamp=icon && getComputedStyle(icon).display!=='none' ? icon : cell;
            const button=lamp.closest('a') || cell;
            if (${disable === true}) button.setAttribute('aria-disabled','true');
            if (${disable === false}) button.removeAttribute('aria-disabled');
            const style=getComputedStyle(lamp,'::before');
            return [style.backgroundImage,style.filter,style.transform,style.backgroundColor];
        })()`);
    }
    async function pixels(state) {
        const area = {x:point.x-9,y:point.y-9,width:18,height:18};
        const image = await wc.capturePage(area);
        assert(!image.isEmpty());
        fs.writeFileSync(path.join(output,layout+'-'+role+'-'+state+'.png'),image.toPNG());
    }
    if (role === 'close') {
        const {BrowserWindow} = require('electron');
        const win = BrowserWindow.fromWebContents(wc);
        const {bindCaptionActivation} = await import('../../caption-activation.mjs');
        await wc.executeJavaScript('window.undoCaption = ('+bindCaptionActivation.toString()+')(); void 0');
        win.hide();
        await wait();
        assert.equal((await face())[3], 'rgb(181, 181, 181)');
        win.show(); win.focus(); wc.focus();
        await wait();
        assert.equal((await face())[3], 'rgb(255, 95, 87)');
        await wc.executeJavaScript('window.undoCaption(); delete window.undoCaption');
    }
    input('mouseMove');
    await wait();
    const [pattern, filter, rotation] = await face();
    assert.equal((pattern.match(/linear-gradient/g)||[]).length,role==='min' ? 1 : 2,role+' '+pattern);
    assert.equal(rotation !== 'none',role==='close');
    assert.equal(filter,'none');
    await pixels('hover');
    const off = await face(true);
    assert.deepEqual(off,['none','none','none','rgb(150, 150, 150)']);
    // Computed style may already be gray while capturePage still sees the hover frame.
    await wait();
    await pixels('disabled');
    await face(false);
    input('mouseDown');
    await wait();
    const down = await face();
    assert.equal(down[0],pattern);
    assert.equal(down[1],'brightness(0.72)');
    await pixels('pressed');
    input('mouseUp');
};
