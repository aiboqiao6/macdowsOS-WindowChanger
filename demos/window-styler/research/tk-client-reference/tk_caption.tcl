# Windows Tcl/Tk 8.6. Only the interpreter that explicitly starts this module
# is affected. Widget names and command bindings are owned by the application.
if {[package provide WindowChangerTk] ne {}} return
namespace eval ::wcTk {
    variable dir [file dirname [file normalize [info script]]]
    variable active 0
    variable busy 0
    variable seq 0
    variable slots
    variable cache
    variable pending
    variable lastError {}
    variable colors {1 ff5f57 2 ffbd2e 4 28c840}
}
proc ::wcTk::chunk {tag bytes} {
    return [binary format Ia*a*I [string length $bytes] $tag $bytes [zlib crc32 $tag$bytes]]
}
proc ::wcTk::lamp {width diameter rgb} {
    variable cache
    if {[info exists cache($width,$diameter,$rgb)]} {return $cache($width,$diameter,$rgb)}
    # Generate only the icon. Tk handles positioning and input.
    set color [binary format H6 $rgb]
    set raw {}
    for {set y 0} {$y < $diameter} {incr y} {
        append raw \x00
        for {set x 0} {$x < $width} {incr x} {
            set d [expr {hypot($x+.5-$width*.5,$y+.5-$diameter*.5)}]
            append raw $color [binary format c [expr {round(255*min(1,max(0,($diameter+1)*.5-$d)))}]]
        }
    }
    set data "\x89PNG\r\n\x1a\n"
    append data [chunk IHDR [binary format IIccccc $width $diameter 8 6 0 0 0]]
    append data [chunk IDAT [zlib compress $raw]] [chunk IEND {}]
    return [set cache($width,$diameter,$rgb) [image create photo -format png -data $data]]
}
proc ::wcTk::headings {model} {
    if {$model eq {}} {return {}}
    if {![winfo exists $model] || [winfo class $model] ne "Menu" || [$model cget -postcommand] ne {}} {
        error "unsupported menu model"
    }
    set items {}
    set last [$model index end]
    for {set i 0} {$last ne "none" && $i <= $last} {incr i} {
        if {[$model type $i] eq "tearoff"} continue
        if {[$model type $i] ne "cascade" || [$model entrycget $i -image] ne {} ||
            [$model entrycget $i -bitmap] ne {}} {error "non-cascade header"}
        set sub [$model entrycget $i -menu]
        if {![winfo exists $sub]} {error "menu not ready"}
        lappend items [list [$model entrycget $i -label] [$model entrycget $i -underline] \
                           [$model entrycget $i -state] $sub]
    }
    if {![llength $items]} {error "empty menu"}
    return $items
}
proc ::wcTk::menuButton {b text underline state model} {
    menubutton $b -text $text -underline $underline -state $state -font TkMenuFont \
        -bg SystemMenu -fg SystemMenuText -activebackground SystemHighlight \
        -activeforeground SystemHighlightText -relief flat -bd 0 -highlightthickness 0 -padx 4p -pady 1p
    $model clone $b.popup normal
    $b configure -menu $b.popup
}
proc ::wcTk::fit {bar} {
    if {![winfo exists $bar.strip] || ![winfo exists $bar.more]} return
    if {[winfo width $bar] > 1 && [winfo reqwidth $bar.strip] > [winfo width $bar]} {
        set chosen more; set other strip
    } else {
        set chosen strip; set other more
    }
    if {[winfo manager $bar.$chosen] eq {}} {
        pack forget $bar.$other
        pack $bar.$chosen -side left
    }
}
proc ::wcTk::menuKey {w key flags} {
    variable slots
    if {![info exists slots($w)] || ($flags & 5)} {return 0}
    set bar [dict get $slots($w) bar]
    if {![winfo exists $bar.strip]} {return 0}
    foreach b [pack slaves $bar.strip] {
        set i [$b cget -underline]
        if {[$b cget -state] eq "disabled"} continue
        if {$key eq "F10" || ($i >= 0 && [string equal -nocase $key [string index [$b cget -text] $i]])} {
            if {[winfo manager $bar.more] ne {}} {set b $bar.more}
            ::tk::MbPost $b
            return 1
        }
    }
    return 0
}
proc ::wcTk::untraceMenu {w} {
    variable slots
    set old [dict get $slots($w) model]
    if {$old ne {} && [winfo exists $old]} {
        trace remove execution $old leave [list ::wcTk::changed $w]
    }
}
proc ::wcTk::rebuildMenu {w model} {
    variable slots
    set items [headings $model]
    dict incr slots($w) revision
    untraceMenu $w
    dict set slots($w) model $model
    set bar [dict get $slots($w) bar]
    set row [dict get $slots($w) row]
    if {[winfo exists $bar]} {destroy $bar}
    if {$model eq {}} return
    frame $bar -bd 0 -bg SystemMenu
    frame $bar.strip -bd 0 -bg SystemMenu
    set n 0
    foreach item $items {
        set b $bar.strip.b[incr n]
        menuButton $b {*}$item
        pack $b -side left
    }
    menuButton $bar.more \u2026 -1 normal $model
    fit $bar
    bind $bar <Configure> [list ::wcTk::fit $bar]
    if {[winfo manager $row] eq "pack"} {
        pack $bar -after $row -side top -fill x
    } else {
        pack $bar -before [lindex [pack slaves $w] 0] -side top -fill x
    }
    if {[$w cget -menu] ne {}} {$w configure -menu {}}
    trace add execution $model leave [list ::wcTk::changed $w]
}
proc ::wcTk::changed {w cmd status result phase} {
    variable slots
    if {$status || ![info exists slots($w)]} return
    set op [lindex $cmd 1]
    if {$op ni {add insert delete entryconfigure configure}} return
    if {($op eq "entryconfigure" && [llength $cmd] < 5) ||
        ($op eq "configure" && [llength $cmd] < 4)} return
    dict set slots($w) menusDirty 1
    dict incr slots($w) revision
    queue $w
}
proc ::wcTk::press {w role} {
    variable slots
    sync $w
    if {![info exists slots($w)]} return
    dict set slots($w) press [list $role [dict get $slots($w) revision]]
}
proc ::wcTk::invoke {w role} {
    variable slots
    if {![info exists slots($w)]} return
    # System shortcuts can change the window between two invocations. Read
    # the command state at use, without observing desktop resize activity.
    sync $w
    if {![info exists slots($w)]} return
    set current $slots($w)
    if {$role in {1 2 4}} {
        set p [dict get $current press]
        dict set slots($w) press {}
        if {$p ne {} && $p ne [list $role [dict get $current revision]]} return
    }
    if {[dict get $current state]} {
        ::windowChangerCaptionV1 3 {*}[dict get $current handles] $role [dict get $current state]
        if {[info exists slots($w)]} {queue $w}
    }
}
proc ::wcTk::redraw {w} {
    variable slots
    variable colors
    set state $slots($w)
    set row [dict get $state row]
    if {![winfo exists $row] || [lindex [pack slaves $w] 0] ne $row || [wm overrideredirect $w]} {
        error "lost title layout"
    }
    set model [$w cget -menu]
    if {$model ne {} || [dict get $state menusDirty]} {
        if {$model eq {}} {set model [dict get $state model]}
        rebuildMenu $w $model
        dict set slots($w) menusDirty 0
    }
    set key [list [wm frame $w] [winfo id $w] [winfo id $row]]
    lassign [::windowChangerCaptionV1 0 {*}[lrange $key 0 1]] mask height edge
    if {!$mask} {error "no native frame"}
    set dpi [winfo fpixels $w 1i]
    set width [expr {max(1,round(20*$dpi/96))}]
    set size [expr {max(1,min($height,round(12*$dpi/96)))}]
    set theme [ttk::style theme use]
    set inset [expr {round(8*$dpi/96)}]
    set drawing [list $theme $mask $width $size $height $inset]
    if {$drawing ne [dict get $state drawing]} {
        dict incr slots($w) revision
        ttk::style layout WindowChanger.Light.TButton {Button.label -sticky nswe}
        ttk::style configure WindowChanger.Light.TButton -anchor center -padding 0 -borderwidth 0
        $row configure -height $height
        dict for {role color} $colors {
            set b $row.b$role
            pack forget $b
            if {!($mask & $role)} continue
            set dark {}
            foreach part [regexp -all -inline {..} $color] {
                append dark [format %02x [expr {[scan $part %x]/2}]]
            }
            $b configure -image [list [lamp $width $size $color] disabled [lamp $width $size 969696] \
                pressed [lamp $width $size $dark]] -state [expr {$mask & ($role<<8) ? "normal" : "disabled"}]
            pack $b -side left -fill y -before $row.title -padx [list [expr {$role == 1 ? $inset : 0}] 0]
        }
        dict set slots($w) drawing $drawing
    }
    if {[winfo pixels $w [$w cget -bd]] != $edge} {$w configure -bd $edge}
    if {[$row.title cget -text] ne [wm title $w]} {$row.title configure -text [wm title $w]}
    set old [dict get $state handles]
    if {$key ne $old} {
        dict incr slots($w) revision
        if {[llength $old]} {::windowChangerCaptionV1 2 {*}$old}
        if {![::windowChangerCaptionV1 1 {*}$key]} {error "native title mount failed"}
        dict set slots($w) handles $key
    }
    dict set slots($w) state $mask
}

proc ::wcTk::cancel {w} {
    variable pending
    if {[info exists pending($w)]} {
        after cancel $pending($w)
        unset pending($w)
    }
}
proc ::wcTk::queue {w} {
    variable pending
    if {![info exists pending($w)]} {set pending($w) [after idle [list ::wcTk::sync $w]]}
}
proc ::wcTk::sync {w} {
    variable busy
    variable slots
    variable lastError
    cancel $w
    if {$busy || ![info exists slots($w)]} return
    set busy 1
    try {
        redraw $w
    } on error {msg opts} {
        set lastError [dict get $opts -errorinfo]
        detach $w
    } finally {
        set busy 0
    }
}
proc ::wcTk::clean {w} {
    variable slots
    cancel $w
    if {[info exists slots($w)]} {
        untraceMenu $w
        unset slots($w)
    }
}
proc ::wcTk::detach {w} {
    variable slots
    variable busy
    if {![info exists slots($w)]} return
    set state $slots($w)
    clean $w
    if {![winfo exists $w]} return
    set prev $busy
    set busy 1
    try {
        trace remove execution $w leave [list ::wcTk::configureDone $w]
        dict for {event script} [dict get $state bindings] {
            bind $w $event [string map [list $script {}] [bind $w $event]]
        }
        set key [dict get $state handles]
        if {[llength $key]} {::windowChangerCaptionV1 2 {*}$key}
        destroy [dict get $state row] [dict get $state bar]
        if {![llength [grid slaves $w]]} {pack propagate $w [dict get $state propagate]}
        $w configure -bd [dict get $state border]
        set m [dict get $state model]
        if {$m ne {} && [winfo exists $m] && [$w cget -menu] eq {}} {$w configure -menu $m}
    } finally {set busy $prev}
}
proc ::wcTk::configureDone {w cmd status result phase} {
    variable busy
    variable slots
    if {$busy || $status || ![info exists slots($w)] || [llength $cmd] < 4 ||
        ![string match conf* [lindex $cmd 1]]} return
    if {"-menu" in $cmd} {
        if {[$w cget -menu] eq {}} {
            untraceMenu $w
            dict set slots($w) model {}
        }
        dict set slots($w) menusDirty 1
        dict incr slots($w) revision
        sync $w
    }
}
proc ::wcTk::eligible {w} {
    if {![winfo exists $w] || [winfo toplevel $w] ne $w || [winfo ismapped $w] ||
        [wm overrideredirect $w] || [$w cget -use] ne {} ||
        [winfo pixels $w [$w cget -bd]] || [winfo pixels $w [$w cget -highlightthickness]] ||
        ![llength [pack slaves $w]] || [llength [grid slaves $w]]} {return 0}
    # A passive theme background may fill the same client. It stays underneath
    # the original widgets, with its own placement completely untouched.
    set bg [place slaves $w]
    if {[llength $bg]} {
        if {[llength $bg] != 1 || [winfo class $bg] ne "TFrame" || [llength [winfo children $bg]]} {return 0}
        set spec [place info $bg]
        if {[dict get $spec -relwidth] != 1 || [dict get $spec -relheight] != 1} {return 0}
    }
    return [expr {![catch {headings [$w cget -menu]}]}]
}
proc ::wcTk::mount {w} {
    variable slots
    variable colors
    variable seq
    set prefix [expr {$w eq "." ? "" : $w}]
    set row $prefix.wcTitle[incr seq]
    set bar $prefix.wcMenu$seq
    if {[winfo exists $row] || [winfo exists $bar]} {error "reserved layout name occupied"}
    set slots($w) [dict create row $row bar $bar model {} drawing {} handles {} state 0 \
        revision 0 press {} bindings {} menusDirty 0 propagate [pack propagate $w] border [$w cget -bd]]
    frame $row -bd 0 -highlightthickness 0 -takefocus 0
    pack propagate $row 0
    dict for {role color} $colors {
        ttk::button $row.b$role -takefocus 1 -command [list ::wcTk::invoke $w $role]
        bind $row.b$role <ButtonPress-1> [list ::wcTk::press $w $role]
        bind $row.b$role <KeyPress> [list dict set ::wcTk::slots($w) press {}]
    }
    label $row.title -font TkCaptionFont -anchor w -bd 0 -highlightthickness 0
    pack $row.title -side left -fill both -expand 1
    bind $row.title <ButtonPress-1> [list ::wcTk::invoke $w 8]
    bind $row.title <ButtonPress-3> [list ::wcTk::invoke $w 16]
    bind $row.title <Double-Button-1> [list ::wcTk::invoke $w 4]
    set menu [$w cget -menu]
    if {$menu ne {}} {rebuildMenu $w $menu}
    update idletasks
    if {![winfo exists $w] || [winfo ismapped $w]} {error "host changed during setup"}
    if {[wm frame $w] eq [winfo id $w]} {raise $w}
    pack propagate $w 0
    pack $row -fill x -side top -before [lindex [pack slaves $w] 0]
    redraw $w
    dict for {role color} $colors {$row.b$role configure -style WindowChanger.Light.TButton}
    bind $row <<ThemeChanged>> [list ::wcTk::queue $w]
    bind $row <Map> [list ::wcTk::queue $w]
    bind $row <Unmap> [list ::wcTk::invalidate $w]
    set keyboard [format {if {[::wcTk::menuKey %s %%K %%s]} {break}} [list $w]]
    foreach event {<Alt-KeyPress> <KeyPress-F10>} {
        dict set slots($w) bindings $event $keyboard
        bind $w $event +$keyboard
    }
    # Use the row's lifetime, not destroy notifications from arbitrary children.
    bind $row <Destroy> [list ::wcTk::clean $w]
    trace add execution $w leave [list ::wcTk::configureDone $w]
    # Only freeze the client while ownership of the native caption changes.
    # Let pack propagate subsequent body and font size requests as before.
    pack propagate $w [dict get $slots($w) propagate]
    update idletasks
}
proc ::wcTk::invalidate {w} {
    variable slots
    if {[info exists slots($w)]} {dict incr slots($w) revision}
}
proc ::wcTk::prepare {w {reason implicit}} {
    variable busy
    variable active
    variable slots
    variable lastError
    if {!$active || $busy || [info exists slots($w)] || ![eligible $w]} return
    if {$reason eq "implicit" && [wm state $w] ne "normal"} return
    set busy 1
    set show [expr {[wm state $w] eq "normal" && $reason ne "show"}]
    try {
        if {[wm state $w] ne "withdrawn"} {wm withdraw $w}
        mount $w
    } on error {msg opts} {
        set lastError [dict get $opts -errorinfo]
        catch {detach $w}
    } finally {
        if {$show && [winfo exists $w]} {
            if {$reason eq "visibility"} {
                after idle [list ::wcTk::reveal $w]
            } else {wm deiconify $w}
        }
        set busy 0
    }
}
proc ::wcTk::reveal {w} {
    if {[winfo exists $w] && [wm state $w] eq "withdrawn"} {wm deiconify $w}
}
proc ::wcTk::windowCommand {cmd args} {
    variable busy
    variable slots
    if {$busy || [llength $cmd] < 3} return
    lassign $cmd ignored op w value
    if {[lindex $args end] eq "enter"} {
        if {$op eq "deiconify" || ($op eq "state" && $value in {normal zoomed iconic})} {
            catch {prepare $w show}
        } elseif {$op in {visibility window} && [winfo exists $w] && [wm state [winfo toplevel $w]] eq "normal"} {
            catch {prepare [winfo toplevel $w] $op}
        }
    } elseif {![lindex $args 0] && [info exists slots($w)] && [llength $cmd] >= 4 &&
              $op in {attributes overrideredirect resizable title state transient}} {
        sync $w
    }
}
proc ::wcTk::created {cmd status result phase} {
    if {!$status} {after idle [list ::wcTk::prepare $result]}
}
proc ::wcTk::destroyWidgets {args} {
    variable slots
    variable busy
    # Some hosts recycle a mapped root by destroying every descendant at
    # once. Retain just our caption lease while their new body is constructed.
    if {!$busy && [llength $args]} {
        foreach w [array names slots] {
            set row [dict get $slots($w) row]
            set bar [dict get $slots($w) bar]
            if {$w in $args || ($row ni $args && $bar ni $args)} continue
            set all 1
            foreach child [winfo children $w] {
                if {$child ni $args} {set all 0; break}
            }
            if {!$all} {
                # A partial removal of a reserved row must never leave the
                # frame without a usable caption. Return the controls first.
                detach $w
                continue
            }
            set index [lsearch -exact $args $row]
            if {$index < 0} continue
            set args [lsearch -all -inline -not -exact $args $row]
            invalidate $w
            untraceMenu $w
            dict set slots($w) model {}
            dict set slots($w) menusDirty 0
            pack propagate $w [dict get $slots($w) propagate]
        }
    }
    if {![llength $args] && [info exists index]} return
    tailcall ::wcTk::nativeDestroy {*}$args
}
proc ::wcTk::start {} {
    variable dir
    variable active
    if {$active} return
    package require Tk 8.6
    if {[info tclversion] ne "8.6" || [tk windowingsystem] ne "win32"} {error "Requires Windows Tk 8.6"}
    if {![llength [info commands ::windowChangerCaptionV1]]} {
        set bits [expr {8*$::tcl_platform(pointerSize)}]
        load [file join $dir WindowCaptionHost$bits.dll] Tkcaptionhost
    }
    rename ::destroy ::wcTk::nativeDestroy
    interp alias {} ::destroy {} ::wcTk::destroyWidgets
    trace add execution ::wm {enter leave} ::wcTk::windowCommand
    trace add execution ::tkwait enter ::wcTk::windowCommand
    trace add execution ::toplevel leave ::wcTk::created
    set active 1
}
proc ::wcTk::stop {} {
    variable active
    variable slots
    variable cache
    if {!$active} return
    set active 0
    trace remove execution ::wm {enter leave} ::wcTk::windowCommand
    trace remove execution ::tkwait enter ::wcTk::windowCommand
    trace remove execution ::toplevel leave ::wcTk::created
    interp alias {} ::destroy {}
    rename ::wcTk::nativeDestroy ::destroy
    foreach w [array names slots] {detach $w}
    foreach name [array names cache] {image delete $cache($name)}
    array unset cache
}
package provide WindowChangerTk 1.0
