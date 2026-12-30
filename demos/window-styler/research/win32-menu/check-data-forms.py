"""Replay installed Win32 dialog resources without running their source programs."""
from hashlib import sha256
from pathlib import Path
import argparse
import runpy
import subprocess

root = Path(__file__).resolve().parents[2]
api = runpy.run_path(str(root / 'research/read-packaged-ui.py'))
help_roles = {
    'helpreport': '26550ac0531dc78b5c79a3584219b7f9bda5c360e8ae1d07fd2e128c894ce450',
    'helpreportone': 'a0a9f020e8a89582524c43948e817ffa76012f10a289324af38b81e3b236b741',
    'helpreportaction': 'b624b50d2894e888908622b721c9092d1d029250e3caf56ab950e20caaafcc22',
    'helpfields': '9a824998bcbefe73b944c5affc8856166b3409718ee8d18a4fafcbe996c6571b',
    'helpseparator': 'd60f544770df85d91642ea475cb935915b4c9991f2e31b4f21f42c9a00f86ae7',
    'helpgroup': 'e1f3d802ac36dbe7e780ab181ffc89d0859d3d972b68515229fade8055b52a40',
    'helpoutput': '8065658e710d616f6d211be1d34903b92a3eb31163dbe41083c727b19bf4f3d6',
}
status_roles = {
    'deferrededit': '512c93356c834770fca27fb18e6271ede046e5679587c3448ef9be8fec2e3bba',
    'statusbitmap': 'c8aba0db8c28a1f202a4b640feea3f8c92d4c51214bf26dec24ddbf2f68dd20e',
    'statusselector': 'c13496a715d1976bd5e15cc7d5cf6609afcaf38131351490e1441169de2b35e9',
    'minprogress': '750a2e9dc2fc47cc3db22ef2b3f3f7de7ff31c7ef43efe62a5940d0b672464ad',
    'mincommands': '103838d15d388ffa04be8a0d52c6a546b984ec67895f07bfb47edf1f2f238364',
    'fixedreport': '8b52e9b29dcdd1501dac5ab6ea0ba403f31cdd0f8656c2e2a39eeb5a5dc86b31',
    'fixedimage': '20c7c8d388a03223de2530ec15325434415e5c067a7a73f03bd04f981a8bb70f',
    'numerictoggle': '47bdfbfadb4cc98dbe0e9044de1f89839a7a9306d068b101ac11081b5b2b8e67',
    'maskedpair': '15dbe6e0ffe262537751c9bc2cce0c5506dce07f49217fde452f9ec3e71ab34e',
    'transferlist': 'cad0c599d2835a85248321e8d24fd1ef9ec9c583a818376b9593f928fa3f3568',
    'richoutput': '04bce99a988e9fbec628801f0489ddcee949d20c1a4c1e1ae24fc415bca51492',
    'infopanel': '709ac83e3ce98e8aa283b84fb908bfec912aeb976d0c2aeb12616e9b59c5e667',
    'loglist': '02fbaa1431e1a17c264f6044ea708bcc262b31badacc1991d2d9719d4dd61b80',
    'picklist': '7b7c2c6e26f5d90fd91a41e613b6d826d3a630582fce61c5c343ddefd41ec27e',
    'logfields': 'f2f082e99ad05edfafd3f193d2870ecd9dcb7c88a172b7c190c6a316f88934db',
    'framedaction': '705c2fbc3f6fd25a05088ef163d0de69ac0db00027f9f7998d64d85d31ba3ae9',
    'actionrows': '146e47e999e604f38c39078217789e09287a8080b399b181100fe9067f0b7c78',
    'pictureactions': '1fc630cb673c8932c4feed1c106c5f91c159939f5b4177c43daf3b4a571ca6fa',
    'checkgroups': '8d7c2cd34b9c527321d48f7ae70fe3ffee5a57099c9e3456c0fe855756faa35c',
    'radiolinks': '380bc695a4d3ac878b40ad075cb2ee6cfba61f0fc41cafc1e3c8c7112c256196',
    'reportstep': 'a38932cc64298e974f26b62c7570279de7fc3e34b5e7152118a34709087a0d6f',
    'toolprogress': 'd8c53ae8852299283554b70e61b1fc688bf05c34fa9bde9cf01fb45ad7dd7eb6',
    'plainprogress': 'e3047f6b9ffcfc7a581aa59505f0e0a9d07b2b20e345b433f980b6adaccae3da',
    'toolfields': '36730a623d0fedb55eda9fe05f0a58ba06d635bf6425e24f7fa67cc11f2ec947',
    'toolpair': '6571cb5ade4fa683ca3d26e4f618abb72763626d9cad2d1c1bae1d657c14f527',
    'textgroup': '38077f272d351d6ed06febc63b81769a162d8e65bc7e94abf826f0005e22f2cd',
    'textack': '971130df67e8f3dd33272ef9a38d897a33be9e212e380de330fa91e5ff408a6b',
    'reportlink': '3251b30755ea2bcdde9835ff06af7e63f2fccaa2cfd3fb373f274ed8d9da7247',
    **help_roles,
    'labeledreport': '544b37b1cb37bbd963eb307694a89bdb0dccbd3ca7158aa1ae4eb7670958c3dc',
    'singlereport': '0ecd886bf02d05ddacd58ac136e20a6277776e613a3094801859a9524c945829',
    'cancelprogress': '3b9c16db26f9561f060dd59ee68eefd033a26bd57d3f4e207cf4b24d5470420c',
    'listactions': '3dad854d2885630fbab3d40574444538d525164d00ebdeedbb54cc60b9619ef9',
    'listfilters': '08b22f137f6a395aac503578496c1ae02de9cc9825e948e3ca8cc9caa88bf98f',
    'editinput': '4c719af047144eca0ada49305d9fc1c2494604fcdd7cbdd5a47664a53fdfa507',
    'bitmapprogress': 'fd5dc94c5342cce78ebf406133f655e3644b151aa52c29f054f777415d450425',
    'focustext': '135b0ec142b22b45e96cf4a77e7b633056e2ee38dab5e5f39f0ca84afa7a5531',
    'canceltext': '99b20ecd7b5fcb32807fb7a278c9e2f472c196f2622e136be7842b6a3c8d6bd9',
}
field_roles = {
    'addresses': 'f0abb7e8df140551b63ce61b16ea4cc346f8d23e5e06dad1c0498d10feaacc0d',
    'ipfields': 'c73e22bd45b8767bf31fb85259bcb5c9e8396a83ceeab574609f22ce078f8e69',
    'netfield': 'f5edd074931513e9367720a175bd1bb3c7e51f5a9d9d77bafcfbc48e1da71147',
    'spin': '49acaabfabff3728120492f1a466e6fff0f48bb2eed19fa7d396b2c28a6a7d81',
    'spincombo': '20c408fb7ddfa7bd11c06574d06e77802a966043d847ddc7e1d80d67413e5f79',
    'timed': 'a57a77ac044bafff33ff26c326f5bfd33e04198788f75ef47bbb35020b93c380',
    'calendar': '36864e283648d91700fff1becfe04db85706f1164012d4151b68110281431906',
    'slidercombo': '45adc97907dcf4fe9bfa24af05bdc502c2abad5549e0deed287033bd0e662f53',
    'slideredit': 'aecbff391434f6c36850c1da325b101921f92bf74be11133c3fe6efd226f3aa2',
}
scroll_roles = {
    'binaryfield': 'f51c5325a246df0002ff4f078d581416decade1c99c9945cb635f3e4f084a80f',
    'column': 'c352b5e7c7f7f6f25dbea28d20f59ae5675c19f58cca90dd3496ee92c5bde073',
    'columnset': 'b634a74e2bf3724a7a1d191bba88b273be66bd7c68096ea2e7e440ad3cbb19b0',
    'columninfo': '34ce1e9c08034b442a9df503a213f86287679f2745bc95e624846298feaae0d3',
}
selection_roles = {
    'richlist': 'f91765aaff1c452cdb9bdc67fd07112a84a9b22560d8a6d315d056c98be73079',
    'dropdownedit': '0e82b736829aebc07cddd1959759907a914ba185e39ef3220efdca6f41ad4243',
    'dropdowns': 'ce1b81ed3875dc47965b1804547fd74cff41b449bf658c44dc720502640b9095',
    'dropdownresult': '0e4138e5c4381a4877c6d0417c9cece20b88fd2441ac86d54b8064c627a68c2c',
    'dropdownchecks': '64c859c17cc6558deea21030cd0f822984c10624091fb12a087e75ef62fe4d87',
}
report_roles = {
    'searchstatus': 'c47d2cf2b00c581ee88a574d17f5ba4f2ddada87b5898739a3b414857e6b3ae2',
    'searchtree': '6fbb16ad7015bc730abc7cbcc1a119bd989e5efd1a85e10bbfc43ddcfa1cd3d3',
    'reportinputs': '8eaf4c07155bfe4622bcb9e1714c42a72420e36627ae8d23a36b7e8d3979f449',
    'reportquery': 'd34166b308a385c049046f9cee0eee2b808dabea03bb40721904dbf2d7d2b563',
    'reportoptions': 'bcddbf1e777983824a71ef9e5a0f5a6ccc17e11cb49fc358cd67bccf0daad7fb',
    'reporttoggles': '428d6c94dadca3889ac35323546708405f7b39eedef384b816fab7d8a4afc517',
    'reportfields': '217580c6e30c02942e57ce6d13100597d79fc04819762b12e96e789e0207903b',
    'reportshort': 'be3db26cc8500683ec329d907930964f71ad4a850a1c9f4057af3a5afa8f19a9',
}
message_roles = {
    'commandpair': '2a88ed96c41f65b88369dc5f7357135a84302af3a3c656de78417d9bf4b5af0e',
    'commandtrio': 'b4930f4d9c44f1e2c2274943674e046efd3e06f5c8e1889c3cf7698a1d08afbd',
    'linknotice': '8025ac965ffa172d2ca688279d7caa0ea13f99ff64c404127ab7a6e1408affb8',
    'modallink': 'f9f755e017b776debe20635f2b2c4a08b14ab754b07762f9819ae4186138aba5',
    'richnotice': '465ef4ebbcdffaf81b26271383ea8be9f374f477e6fd64a1f94c2b92e895d93a',
    'paintedconfirm': '4dce277e2f757cc3c61c284e45f3d8970a77d3954710b84e2e03033ece039e08',
    'cancelnotice': '2213fd571b3c35ab7ace427d436d56b1ac4f68f39f0c8ecdaca53edf000ddc2a',
    'iconabout': 'fc92f3420af152c22c2d6603e561f2e2a1f9d2835875d92db19d34a622920188',
}
progress_roles = {
    'progresslinks': '82766ebf22bd1cd095a124939208a3b61e4f263452dc46a4045eb6e49bd10e4e',
    'progressstrip': '929356d9c115218ed9d7bbad3120ae5e1abdfbeb0b91c0dc33fe3e4080623216',
    'progressanimation': '960a7953510d76fcddd886cfda127c14ae3923f29e23e9b32ed6b7a5131aa46f',
}
sizing_tabs = {
    'querytabs': '84bbe3fcb75c9764745a3ebcfd7f44cf6ed1602188858f5bf5cd175470d22f0a',
    'tabaccept': '2fe5d75bc9bf5f42af7810f5bd730a7654649f42f15dc303787045899933e261',
    'tabqueries': '5d1ee67e7334355ce01c1b6abdcc0c76694622d8b50df5a20947c74697bd5c1d',
    'tabresults': '7df8bb890605dcac6f80551d1c4877fc284653c7331304c8cef84a5ef3185c67',
}
tree_roles = {
    'treegrip': '620ac69436cf72ff78f59980cd3a4f61479b20e49a5a3335d3dd5281f5662836',
    'treeactions': 'e0964b743d9b116f696fcf205fab64a0fe2dff5f8102c04ec918b4bf1dbce9a3',
    'treestandalone': 'e0368772bad60f2b6944f95aa8d79627b43805631b05b529b9e670f672d195f8',
}
late_roles = {
    'lateprint': 'eefcb6b81feb9c6f6daeef46d269f5b90e21fbe34b5ef5c2eb18531577461be6',
    'lateweb': 'f85cf6d08ce1410be54c0bfcc5d5a76def9766f506c755c5fee6fcc0cb978c28',
    'latewebfixed': '5611a1355f555cde98f7c4522c3674e17828b44446f492c79955207a747c83bd',
    'latewebwide': '5e90a9991288275609708997c40a9b38212b15e1251ccd0f9c84bfff55b1442c',
    'latenetwork': 'abc6c7b61cf3509920eb69f10e327f5a7431d4ce31927bfcb701cd778f83d654',
    'latepanel': '5d92a9cf036a05c1319a82a067ee7d13c0a98add0c43333df7af45f985cc0f91',
    'latehelp': '4bd1fc6be629b99e3ae6e85a8c9108f508dde790900a1f75634c80c414a3e5a0',
    'lateshell': 'ba268e91d7055177655ae25600b325e4afce1661e9ddbefbdf4979fd703dde3a',
    'latemedia': 'e6728fc336cc96a7042a28d2eeb82009b3e5a969173a22e39795a1badc24ef1e',
    'lateacl1': '3c9c17ad8b34f3dbecb4e6cdfd6df07b3767b1e594916c338d82fc92d886444d',
    'lateacl2': 'f8816affd81dc4cb8b409397d50287f377f8f1e9af52b1de5edc827b7660aee2',
    'lateacl3': '933869b7ec68ca886c899eaa3e5f48cf57105f5faaaf01a86628850433655081',
    'latewebfull': 'dc4ef9f5330aa98bca56589f36ad6704f67b37cd0cb6c5961f85d8d6acd57d19',
    'lateshellmin': '8b1251241c4af1a7783b8e6218464a36057b86b198e38d2b2b98611ab3a46a2e',
}
templates = {
    **late_roles,
    'textgrip': '7f992101231f5e6e1c0456ef999d98e5dd47201b9f0bca745c8b9e7e1669c930',
    **tree_roles,
    **sizing_tabs,
    'listaccept': 'ba1ecd6c75068fee0f6cd199ac4254173c345ee3fcd55c40d5d79785b154d252',
    **progress_roles,
    **message_roles,
    'treepicker': '076d94be56f57c7dda60450c0245f32d12ad74647ae62833d9686760ab69cc3e',
    **report_roles,
    **selection_roles,
    **scroll_roles,
    **field_roles,
    **status_roles,
    'notice': '0053cb7cefe992a5b4699b70f32c39e03222e7cd81de38af9ee0f641f670e22b',
    'about': '72c0313c7371d5061e3bd3e3ebf6db13cabe6bd3e1b6026c613f14734ac11761',
    'filters': '4f901406ec0d5ba512f8668dff2e7fec27aa9f57f6117a80baf5e02c1ad58323',
    'tabactions': '56100abb7c0d445abe6be7f28ca9e3d96263c42c33247435b303aeb28ad7c233',
    'tabs': '8895f5bbf80949ac26f6a71756e72045fe6ec74eaad39c73d36d28239213d294',
}


def extract(source, role, target):
    def record(_, raw):
        if sha256(raw).hexdigest() == templates[role]:
            target.write_bytes(raw)
    api['safe_size'](source)
    api['inspect_module'](source, api['dialogs']['resources']['reader'](on_dialog=record))
    if not target.exists():
        raise ValueError(f'No matching {role} resource in {source}')


def check(build, runner, output, role, source):
    output.mkdir(parents=True, exist_ok=False)
    template = output / 'template.dlg'
    extract(source, role, template)
    log = output / 'dialog.log'
    desktop = output / 'desktop.log'
    mode = '--min-progress' if role in progress_roles else '--message' if role in message_roles else '--list-policy' if role == 'reportfields' else '--details' if role == 'treepicker' or role in tree_roles or role in report_roles else '--tabs' if role == 'tabactions' else '--selections' if role in selection_roles else '--scroll-fields' if role in scroll_roles else '--fields' if role in field_roles else '--status' if role in status_roles else '--choice' if role == 'listaccept' else '--' + role
    if role in late_roles:
        mode = '--early-action' if role in ('latepanel', 'lateacl2', 'latewebwide') else '--empty'
    if role == 'textgrip':
        mode = '--details'
    if role in sizing_tabs:
        mode = '--sizing-tabs'
    with desktop.open('wb') as stream:
        result = subprocess.run([
            runner, '--inactive', '--timeout-ms', '13500', '--startup-desktop',
            build / 'InstalledWindowProbe.exe', build / 'ControllerTestHost.exe',
            '--observe-ms', '1550', '--require-pre-show', '--restoration-snapshots',
            '--layout-buttons', output / 'tree', 'PageWizard', build / 'Win32WizardDialogProbe.exe',
            subprocess.list2cmdline([template, log, mode] + ([source] if role in ("logfields", "deferrededit") else []))
        ], stdout=stream, stderr=subprocess.STDOUT)
    record = desktop.read_text(encoding='utf8', errors='replace')
    fixture = log.read_text() if log.exists() else ''
    fields = ['ownedAtShowNotification=1', 'synchronous=1', 'fixtureFirstPaint=2',
              'adapter=301', 'originalLayoutReady=1', 'moduleOriginVerified=1']
    expected = {'notice': 'actions=0', 'about': 'actions=1'}.get(role, 'pageChanges=4 stale=0')
    if role in late_roles:
        expected = 'actions=2'
    if role in progress_roles:
        expected = 'progress=73 actions=' + ('3' if role == 'progresslinks' else '1')
    if role in message_roles:
        expected = ('actions=3' if role == 'commandtrio' else 'actions=2'
                    if role in ('paintedconfirm','richnotice','commandpair') else 'actions=1')
    if role == 'listaccept':
        expected = 'actions=2 veto=1'
    if role == 'treepicker' or role in tree_roles:
        expected = 'treeChanges=4 stale=0'
        if f"actions={3 if role == 'treeactions' else 2} veto=1" not in fixture:
            raise RuntimeError(f'Missing original tree actions in {log}')
    if role == 'searchtree' and 'treeChanges=4 stale=0' not in fixture:
        raise RuntimeError(f'Missing search tree changes in {log}')
    if role in ('searchtree', 'searchstatus') and 'inactive=1' not in fixture:
        raise RuntimeError(f'Missing inactive action in {log}')
    if role in report_roles:
        expected = 'listChanges=4 stale=0'
        if role == 'reportfields' and 'ranges=2 checks=' not in fixture:
            raise RuntimeError(f'Missing range and checkbox results in {log}')
    if role in sizing_tabs:
        count = dict(tabaccept=2, tabqueries=3, tabresults=7, querytabs=4)[role]
        expected = f'changes=4 buttons={count} veto=1'
        if ('extendedDropdowns=2 stale=0' if role in ('tabqueries','querytabs') else 'directPages=2 stale=0') not in fixture:
            raise RuntimeError(f'Page selection did not invalidate old close in {log}')
    if role == 'tabactions':
        expected = 'directPages=2 stale=0'
    if role == 'tabs' and 'extendedDropdowns=2 stale=0' not in fixture:
        raise RuntimeError(f'Check ComboBoxEx interaction in {log}')
    if role in selection_roles:
        counts = dict(richlist=0, dropdownedit=2, dropdowns=2, dropdownresult=1, dropdownchecks=4)
        expected = f"selections=1 actions={counts[role]}"
        if role == 'dropdownchecks' and 'comboEdits=2 stale=0' not in fixture:
            raise RuntimeError(f'Missing editable combo close policy in {log}')
    if role in field_roles:
        counts = dict(addresses=3, ipfields=2, netfield=1, spin=1, spincombo=2, timed=1, calendar=5, slidercombo=5, slideredit=3)
        expected = f'fields={counts[role]} actions=1'
        if role == 'calendar':
            expected = f'fields={counts[role]} calendarOpens=2 stale=0\nactions=1'
    if role in scroll_roles:
        expected = f"scrollFields={5 if role == 'columnset' else 1} actions=1"
    if role in status_roles:
        expected = "actions=0" if role in ("richoutput", "bitmapprogress", "focustext", "singlereport", "labeledreport") else "actions=1"
    if role == 'textgrip':
        expected = 'edits=1 toggles=0 actions=3'
    if role in ('textgroup', 'reportlink'):
        expected = 'actions=0'
    if role in help_roles:
        expected = 'help=2 actions=0'
    if (result.returncode or 'FAIL' in fixture or 'restored=1 failures=0' not in fixture or
            expected not in fixture or
            'veto=1 mixed=0 failures=0' not in fixture or 'restored=1 aliveOwned=1' not in record or
            not any(all(field in row for field in fields) for row in record.splitlines())):
        raise RuntimeError(f'Check {desktop} and {log}')
    print(role, fixture.strip())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('role', choices=templates)
    parser.add_argument('source', type=Path)
    parser.add_argument('build', type=Path, help='Release directory with the probe and adapter')
    parser.add_argument('output', type=Path)
    parser.add_argument('--runner', type=Path, default=root.parents[1] / 'out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe')
    args = parser.parse_args()
    check(args.build.resolve(), args.runner.resolve(), args.output.resolve(), args.role, args.source.resolve())
