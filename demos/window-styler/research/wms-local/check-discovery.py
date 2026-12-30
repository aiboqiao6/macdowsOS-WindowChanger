"""A close-only owner, a child declared first, and an absolute openView command."""
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from wms_prepare import discover_views

markup = b"""<THEME>
<VIEW id="Notes" titleBar="false">
  <BUTTONELEMENT id="Dismiss" onClick="theme.savePreference('Notes','false');view.close()"/>
</VIEW>
<VIEW id="Desk" titleBar="false" scriptFile="actions.js">
  <BUTTONELEMENT id="ExitDesk" onClick="view.close()"/>
  <BUTTONELEMENT id="ShowPad" onClick="flip()"/>
</VIEW></THEME>"""
script = b"""
// function flip(){}
function flip(){
 var flag; flag=theme.loadPreference('Notes');
 if(flag!='true'){
   theme.savePreference('Notes','true'); theme.openView('Notes');
 }else{
   theme.savePreference('Notes','false'); theme.closeView('Notes');
 }
}"""
assert discover_views(markup, {'actions.js': script}) == (['Desk', 'Notes'], 'Desk', [('ShowPad', 'Notes')])
try:
    discover_views(markup, {'actions.js': script.replace(b"closeView('Notes')", b"closeView('Desk')")})
except ValueError as error:
    assert 'unique preference switch' in str(error)
else:
    raise AssertionError('Accepted mismatched close target')
print('PASS renamed controls, close-only owner first, openView, mismatched target rejected')
