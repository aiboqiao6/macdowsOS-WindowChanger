lassign $argv wcApp wcOut wcHost
set wcLog [open $wcOut w]
proc note {args} {puts $::wcLog $args; flush $::wcLog}
proc bgerror msg {note ERROR $msg $::errorInfo;exit 2}
proc tk_messageBox {args} {note MESSAGE $args;exit 3}
proc expect {test} {if {![uplevel 1 [list expr $test]]} {error "failed $test: $::wcTk::lastError"}}
set wcMaps {}
set wcDialogs 0
set wcPhase initial
proc mappedTitle {w} {
    if {$w eq ".vpane" && $::wcPhase in {picker work}} {
        set ::wcPhase work
        if {![info exists ::wcPaneReady]} {
            set ::wcPaneReady 1
            after idle checkRoot
        }
    }
    if {[winfo toplevel $w] ne $w || [winfo class $w] eq "Menu" || [wm overrideredirect $w]} return
    note map $w [wm title $w] [pack slaves $w] [place slaves $w] [info exists ::wcTk::slots($w)] $::wcTk::lastError
    expect {[info exists ::wcTk::slots($w)]}
    set row [dict get $::wcTk::slots($w) row]
    expect {[lindex [pack slaves $w] 0] eq $row && [$w cget -menu] eq {}}
    lappend ::wcMaps $w
    if {$w eq "." && $::wcPhase eq "initial" && ![info exists ::wcRootReady]} {
        set ::wcRootReady 1
        bind $row.b4 <Expose> [list rootPaint $row.b4]
    }
    if {$w ne "."} {
        bind $row.b1 <Expose> [list onPaint $w $row.b1]
    }
}
proc rootPaint {b} {
    bind $b <Expose> {}
    after idle checkRoot
}
proc onPaint {w b} {
    bind $b <Expose> {}
    after idle [list closeTitle $w]
}
proc closeTitle {w} {
    set row [dict get $::wcTk::slots($w) row]
    expect {[winfo ismapped $row.b1]}
    note child $w [pack slaves $row]
    incr ::wcDialogs
    $row.b1 invoke
}
proc checkRoot {} {
    set state $::wcTk::slots(.)
    set row [dict get $state row]
    set bar [dict get $state bar]
    note root $::wcPhase [wm title .] [winfo width .] [winfo height .] [dict get $state handles] [pack slaves .] [pack slaves $bar.strip]
    expect {[winfo ismapped $row.b1] && [winfo ismapped $row.b2] && [winfo ismapped $row.b4]}
    expect {[pack slaves $row] eq [list $row.b1 $row.b2 $row.b4 $row.title]}
    expect {[winfo width $row.b1] == [winfo width $row.b2] && [winfo width $row.b1] == [winfo width $row.b4]}
    expect {[$row.title cget -text] eq [wm title .]}
    if {[winfo exists .body.recentlist]} {
        set ::wcFirst [dict get $state handles]
        set ::wcPhase picker
        set help $bar.strip.b2.popup
        $help invoke 0
        expect {$::wcDialogs == 1}
        set recent $bar.strip.b1.popup
        set found 0
        for {set i 0} {$i <= [$recent index end]} {incr i} {
            if {[$recent type $i] eq "command" && [string match "*sample repo*" [$recent entrycget $i -label]]} {
                set found 1
                ::wcTk::press . 1
                $recent invoke $i
                break
            }
        }
        expect {$found}
        set ::wcPhase work
        # The workspace maps asynchronously after repository discovery.
        return
    }
    if {$::wcPhase eq "work"} {
        expect {[dict get $state handles] eq $::wcFirst}
        expect {[winfo exists .vpane] && [winfo ismapped .vpane] && ![winfo exists .body]}
        expect {[llength [pack slaves $bar.strip]] > 2}
        $row.b1 invoke
        update
        expect {[winfo exists .]}
        note PASS recycle [llength $::wcMaps] [winfo width .vpane] [winfo height .vpane]
    } else {
        expect {[winfo ismapped .ctop]}
        set help $bar.strip.b4.popup
        for {set i 0} {$i <= [$help index end]} {incr i} {
            if {[$help type $i] eq "command" && [string match "*About*" [$help entrycget $i -label]]} {
                $help invoke $i
                break
            }
        }
        after 600 finishRoot
        return
    }
    finishRoot
}
proc finishRoot {} {
    expect {$::wcDialogs==1 && [array size ::wcTk::slots]==1}
    set row [dict get $::wcTk::slots(.) row]
    set model [dict get $::wcTk::slots(.) model]
    ttk::style theme use clam
    update
    expect {[winfo ismapped $row.b1]}
    foreach {role wanted} {4 zoomed 4 normal 2 iconic} {
        $row.b$role invoke
        update
        note command $role [wm state .]
        expect {[wm state .] eq $wanted}
    }
    wm deiconify .
    update
    set ::wcVeto 0
    set old [wm protocol . WM_DELETE_WINDOW]
    wm protocol . WM_DELETE_WINDOW {incr ::wcVeto}
    $row.b1 invoke
    update
    expect {$::wcVeto==1}
    wm protocol . WM_DELETE_WINDOW $old
    ::wcTk::stop
    update
    expect {[. cget -menu] eq $model && ![winfo exists $row] && ![array size ::wcTk::slots]}
    expect {![llength [trace info execution $model]] && ![llength [info commands ::wcTk::nativeDestroy]]}
    note PASS first-frame menu theme child commands veto handback
    exit 0
}
bind all <Map> {mappedTitle %W}
note start $wcApp
after 16500 {note timeout;exit 8}
set argv [list $wcApp]
set argc 1
if {[catch {source [file join $wcHost wish_with_titles.tcl]} msg]} {note fatal $msg $errorInfo; exit 4}
