"""Read title layout declarations without executing the installed renderer."""
import hashlib
import re
import runpy
import sys
from pathlib import Path
idx = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'read-entry-electron-packages.py'))['index_archive']
p=Path(sys.argv[1])
a=idx(p)
def read(k):
    start,size,h=a[k]
    with p.open('rb') as f:
        f.seek(start)
        d=f.read(size)
        if h: assert hashlib.sha256(d).hexdigest()==h
        return d.decode('utf-8')
if '--sliding' in sys.argv:
    css = read(next(k for k in a if re.fullmatch(r'dist/dist/video_\w+.css', k)))
    wanted = {'.video-look', '.video-look-hide .video-header-box', '.video-look-Show .video-header-box',
              '.video-look .video-icon-border', '.video-look .video-header-box', '.video-look .video-header'}
    wanted.update('.video-look .video-header .' + name for name in
                  ['video-title', 'video-close', 'video-icon-box', 'video-vip-btn'])
    rules = [s+'{'+b+'}' for s,b in re.findall(r'([^{}]+)\{([^{}]+)\}', css) if s in wanted]
    assert len(rules) == len(wanted) and all('url(' not in r for r in rules)
    Path(sys.argv[2]).write_text('\n'.join(rules), encoding='utf8')
    print(len(rules), 'layout rules')
    sys.exit()
css=read(next(k for k in a if re.fullmatch(r'dist/dist/login_\w+.css', k)))
js=read(next(k for k in a if re.fullmatch(r'dist/dist/login\.\w+.js', k)))
assert all(x in js for x in ['login-page-left drag','login-brand','login-page-right','drag-area','login-icon','type:"minimize"','type:"close"'])
rules=[]
for selector,body in re.findall(r'([^{}]+)\{([^{}]+)\}',css):
    if selector in ['.operation-icon','.drag','.login-container-wrap','.login-container-wrap *','.login-auto-login-mask'] or (
        selector.startswith('.login-container-wrap .login-page-') and selector.endswith(('.login-page-left','.login-page-right','.drag-area','.page-content','.login-brand','.login-brand-logo','.login-brand-des','.login-qr-code-box'))) or selector=='.login-container-wrap .login-icon':
        rules.append(selector+'{'+re.sub(r'background:url\([^;]+;?', '',body)+'}')
assert len(rules)>=15
Path(sys.argv[2]).write_text('\n'.join(rules),encoding='utf8')
print(len(rules),'layout rules')
