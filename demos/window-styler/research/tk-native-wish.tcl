# Run under the real Tcl/Wish launcher on an inactive desktop.
set output [open [lindex $argv 0] w]
proc assert {condition} {
    if {![uplevel 1 [list expr $condition]]} {error "failed $condition"}
}
if {[catch {
    wm withdraw .
    wm geometry . 420x155+100+120
    menu .m -tearoff 0
    menu .m.file -tearoff 0
    .m add cascade -label File -menu .m.file
    .m.file add command -label Test -command {set ::invoked 1}
    . configure -menu .m
    label .child -text Client
    pack .child
    set before [winfo children .]
    wm deiconify .
    update
    assert {[info exists ::wcTk::attached(.)]}
    assert {[winfo children .] eq $before && [pack slaves .] eq ".child"}
    assert {[. cget -menu] eq ".m"}
    .m.file invoke 0
    assert {$::invoked}
    puts $output "PASS [info patchlevel] original model and menu command, no extra child"
    wm title . "Tk native refresh"
    .m add command -label Help -command {set ::invoked 2}
    update
    assert {[::wcTk::present .]}
    .m invoke 1
    assert {$::invoked == 2}
    set layout [list [winfo rooty .] [winfo width .] [winfo height .]]
    ::wcTk::stop
    update
    assert {[winfo children .] eq $before && [lsearch -exact [bindtags .] WindowChangerNativeCaptionV1] < 0}
    assert {[. cget -menu] eq ".m" && [llength [trace info execution ::toplevel]] == 0}
    puts $output "PASS changed menu, title, stop, layout $layout after [winfo rooty .] [winfo width .] [winfo height .]"
} message]} {
    puts $output $::errorInfo
    close $output
    exit 1
}
close $output
exit 0
