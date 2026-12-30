# Run only with the private HOME and throwaway repository from tk-apps.ps1.
if {![info exists env(WC_TK_TEST_ROOT)] || ![file exists [file join $env(WC_TK_TEST_ROOT) marker]]} {exit 12}
namespace eval ::captionCheck {
    variable log [open $::env(WC_TK_TEST_OUTPUT) w]
    fconfigure $log -encoding utf-8 -buffering line
    proc finish {} {
        variable log
        if {[catch {
            set seen 0
            foreach w [array names ::wcTk::attached] {
                if {![winfo exists $w] || ![winfo ismapped $w]} continue
                set menu [$w cget -menu]
                set body [winfo children $w]
                set n 0
                if {$menu ne "" && [$menu index end] ne "none"} {
                    set n [expr {[$menu index end]+1}]
                }
                puts $log "mapped=[winfo ismapped $w] frame=[wm frame $w] children=[llength $body] menu=$n size=[winfo width $w]x[winfo height $w]"
                if {[llength $body] && $n>0 && [winfo width $w]>180 && [winfo height $w]>120} {
                    set seen 1
                    set title [wm title $w]
                    if {![::wcTk::present $w] || [$w cget -menu] ne $menu || [winfo children $w] ne $body} {error "application layout changed"}
                    ::wcTk::stop
                    if {[$w cget -menu] ne $menu || [wm title $w] ne $title || [winfo children $w] ne $body || [info exists ::wcTk::attached($w)]} {error "restore failed"}
                    break
                }
            }
            if {!$seen} {error "no attached application with native menu"}
        } err]} {
            puts $log $::errorInfo
            close $log
            exit 1
        }
        puts $log "PASS installed Tk script, original body and menu preserved through detach"
        close $log
        exit 0
    }
}
set argv0 [lindex $argv 0]
set argv [lrange $argv 1 end]
set argc [llength $argv]
after 3200 ::captionCheck::finish
if {[catch {source $argv0} err]} {
    puts $::captionCheck::log $::errorInfo
    close $::captionCheck::log
    exit 2
}
