"""Verify a new QtHost launch with an empty local form or an empty IDE profile."""
from pathlib import Path
import os, subprocess, sys, re
runner,launcher,plugins,app,folder = [Path(a).resolve() for a in sys.argv[1:]]
assert app.name.lower() in ('designer.exe','qtcreator.exe')
assert (plugins/'generic'/'LaunchObserver.dll').is_file()
if b'"'+app.name.lower().encode()+b'"' in subprocess.check_output(
        ['tasklist.exe','/fi','imagename eq '+app.name,'/fo','csv','/nh']).lower():
    raise SystemExit('An instance is already running')
folder.mkdir()
profile=folder/'temp profile'
profile.mkdir()
(profile/'launch-test.flag').touch()
env=dict(os.environ,QT_PLUGIN_PATH=str(plugins),WC_OBSERVER_PROFILE=str(profile))
for name in ['USERPROFILE','TEMP','TMP','HOME']:
    env[name]=str(profile)
for name in ['APPDATA','LOCALAPPDATA']:
    (profile/name).mkdir()
    env[name]=str(profile/name)
args=[runner,'--inactive','--timeout-ms','26000','--startup-desktop',launcher,'--wait',app,
      '--','-plugin','WindowChangerLaunchCheck']
if app.name.lower()=='designer.exe':
    form=profile/'New Window.ui'
    form.write_text('<ui version="4.0"><class>Blank</class><widget class="QWidget" name="Blank">'
        '<property name="geometry"><rect><x>0</x><y>0</y><width>400</width><height>300</height></rect></property>'
        '</widget><resources/><connections/></ui>',encoding='utf-8')
    args.append(form)
else:
    args+=['-settingspath',profile,'-no-crashcheck']
with (folder/'runner.log').open('xb') as log:
    result=subprocess.run(args,cwd=profile,env=env,stdout=log,stderr=subprocess.STDOUT)
summary=(folder/'runner.log').read_text(encoding='utf8',errors='replace')
print(summary)
report=(profile/'observer.log').read_text(encoding='utf8')
print(report)
if result.returncode or 'child-exit=0; timed-out=0; inactive=1' not in summary or 'plugin=1' not in report:
    raise SystemExit('Incomplete launch')
if app.name.lower()=='designer.exe' and not re.search(r'documents=[1-9]',report):
    raise SystemExit('Expected a lit MDI row')
