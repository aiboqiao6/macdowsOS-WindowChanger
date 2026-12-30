# wish86.exe wish_with_titles.tcl <installed application script> ?args...?
# Only explicit, trusted Tk applications should be passed to this launcher.
if {$argc < 1} {error "Expected a Tk application script"}
source -encoding utf-8 [file join [file dirname [file normalize [info script]]] tk_caption.tcl]
::wcTk::start
# Direct launch bypasses the MSYS bootstrap. Resolve its programs from
# this interpreter's distribution only, without modifying the system PATH.
apply {{} {
    set bin [file dirname [file normalize [info nameofexecutable]]]
    set usr [file normalize [file join $bin .. .. usr bin]]
    if {[file isfile [file join $usr cygpath.exe]] && [file isfile [file join $usr sh.exe]]} {
        set envPath [list [file nativename $bin] [file nativename $usr]]
        if {[info exists ::env(PATH)]} {lappend envPath $::env(PATH)}
        set ::env(PATH) [join $envPath {;}]
    }
}}
set argv0 [file normalize [lindex $argv 0]]
set argv [lrange $argv 1 end]
set argc [llength $argv]
tk appname [file rootname [file tail $argv0]]
wm title . [tk appname]
source $argv0
if {[winfo exists .]} {::wcTk::prepare .}
