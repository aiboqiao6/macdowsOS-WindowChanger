lassign $argv script log host
set out [open $log w]
proc check {script} {
    if {![uplevel 1 [list expr $script]]} {error "failed $script"}
}
proc run {} {
    global host
    source [file join $host tk_caption.tcl]
    wm withdraw .
    ::wcTk::start
    entry .entry -width 40
    pack .entry
    menu .file -tearoff 0
    .file add command -label Test -command {incr ::called}
    menu .m -tearoff 0
    .m add cascade -label File -menu .file
    . configure -menu .m
    wm deiconify .
    update
    set row [dict get $::wcTk::slots(.) row]
    set bar [dict get $::wcTk::slots(.) bar]
    check {[pack propagate .] && [winfo height .entry] == [winfo reqheight .entry]}
    pack [label .footer -text Footer] -side bottom
    update
    check {[winfo ismapped .footer] && [winfo height .footer] == [winfo reqheight .footer]}
    check {[winfo height .entry] == [winfo reqheight .entry]}
    set ::called 0
    .m delete 0 end
    .m add cascade -label Replaced -menu .file
    update
    check {[$bar.strip.b1 cget -text] eq "Replaced"}
    $bar.strip.b1.popup invoke 0
    check {$::called==1}
    destroy $row
    update
    check {![info exists ::wcTk::slots(.)] && [. cget -menu] eq ".m"}
    check {[winfo ismapped .entry] && ![winfo exists $bar]}
    check {![llength [trace info execution .m]] && ![llength [trace info execution .]]}
    .file invoke 0
    check {$::called==2}
    ::wcTk::stop
    check {![llength [trace info execution wm]]}
}
if {[catch run e]} {puts $out "ERROR $e $errorInfo"; close $out; exit 1}
puts $out "PASS Tcl body growth, menu replacement, partial teardown, command handback"
close $out
exit 0
