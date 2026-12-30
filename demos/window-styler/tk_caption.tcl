# Tcl/Tk 8.6, Windows. The existing nonclient frame owns the command
# layout. Only top-level wrappers in this interpreter can participate.
if {[package provide WindowChangerTk] ne {}} return
namespace eval ::wcTk {
    variable dir [file dirname [file normalize [info script]]]
    variable users 0
    variable tag WindowChangerNativeCaptionV1
    variable attached
}
proc ::wcTk::present {w} {
    variable users
    if {!$users || ![winfo exists $w] || [winfo toplevel $w] ne $w ||
        ![winfo ismapped $w] || [wm overrideredirect $w]} {return 0}
    variable attached
    set pair [list [wm frame $w] [winfo id $w]]
    if {![::windowChangerCaptionV1 4 {*}$pair]} {return 0}
    if {[winfo exists $w]} {set attached($w) $pair}
    return 1
}
proc ::wcTk::observe {w} {
    variable tag
    if {![winfo exists $w] || [winfo toplevel $w] ne $w} return
    set tags [bindtags $w]
    if {$tag ni $tags} {bindtags $w [linsert $tags 0 $tag]}
    present $w
}
proc ::wcTk::created {command code result op} {
    if {!$code} {catch {observe $result}}
}
proc ::wcTk::detach {w} {
    variable attached
    variable tag
    if {[winfo exists $w]} {
        set tags [bindtags $w]
        set i [lsearch -exact $tags $tag]
        if {$i >= 0} {bindtags $w [lreplace $tags $i $i]}
        if {[info exists attached($w)]} {
            ::windowChangerCaptionV1 5 {*}$attached($w)
        }
    }
    unset -nocomplain attached($w)
}
proc ::wcTk::visit {w add} {
    if {[winfo toplevel $w] eq $w} {
        if {$add} {observe $w} else {detach $w}
    }
    if {[winfo exists $w]} {
        foreach child [winfo children $w] {
            if {[winfo exists $child]} {visit $child $add}
        }
    }
}
proc ::wcTk::prepare {w} {observe $w}
proc ::wcTk::start {{folder {}}} {
    variable users
    variable tag
    if {$users} {incr users; return}
    package require Tk 8.6
    if {[info tclversion] ne "8.6" || [tk windowingsystem] ne "win32"} {error "Requires Windows Tk 8.6"}
    if {![llength [info commands ::windowChangerCaptionV1]]} {
        if {$folder eq {}} {set folder $::wcTk::dir}
        set bits [expr {8*$::tcl_platform(pointerSize)}]
        load [file join $folder WindowCaptionHost$bits.dll] Tkcaptionhost
    }
    set users 1
    bind $tag <Map> {catch {::wcTk::present %W}}
    bind $tag <Destroy> {unset -nocomplain ::wcTk::attached(%W)}
    trace add execution ::toplevel leave ::wcTk::created
    visit . 1
}
proc ::wcTk::stop {} {
    variable users
    variable tag
    if {!$users || [incr users -1]} return
    trace remove execution ::toplevel leave ::wcTk::created
    if {![llength [info commands ::bind]]} return
    bind $tag <Destroy> {}
    bind $tag <Map> {}
    if {[winfo exists .]} {visit . 0}
}
package provide WindowChangerTk 2.0
