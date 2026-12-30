from pathlib import Path
import os, tempfile, subprocess, sys
git=Path(sys.argv[1]).resolve()
dest=Path(sys.argv[2]).resolve()
case=sys.argv[3]
assert case in ('gui','gitk','cleanup')
dest.mkdir(exist_ok=True, parents=True)
with tempfile.TemporaryDirectory(prefix='caption-tcl-') as tmp:
    home=Path(tmp)
    repo=home/'sample repo'
    cfg=home/'.gitconfig'
    env={k:v for k,v in os.environ.items() if not k.startswith('GIT_')}
    env.update(USERPROFILE=tmp, HOME=tmp, APPDATA=tmp, LOCALAPPDATA=tmp, XDG_CONFIG_HOME=tmp,
               GIT_CEILING_DIRECTORIES=tmp,GIT_CONFIG_NOSYSTEM='1',GIT_CONFIG_GLOBAL=str(cfg), LANG='C')
    def run(*a,where=home):
        subprocess.run(a,cwd=where,env=env,check=True,timeout=21)
    exe=git/'bin/git.exe'
    run(exe,'init','--quiet',repo)
    run(exe,'config','--global','gui.recentrepo',repo.as_posix())
    script=git/'libexec/git-core/git-gui'
    if case.endswith('k'):
        script=git/'bin/gitk'
        run(exe,'-c','user.name=Test','-c','user.email=test@invalid.example','commit','--quiet','--allow-empty','-m','Empty',where=repo)
    probe=Path(__file__).with_name('cleanup.tcl' if case=='cleanup' else 'integration.tcl')
    log=dest/(case+'.txt')
    if log.exists():
        raise FileExistsError(log)
    run(git/'bin/wish86.exe',probe,script,log,Path(sys.argv[4]).resolve(),
        where=repo if case.endswith('k') else home)

    output=log.read_text(encoding='utf8',errors='replace')
    assert 'PASS' in output and 'ERROR' not in output, output
    print(output)
