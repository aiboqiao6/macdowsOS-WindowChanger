// Only this self-owned fixture converts rendered pixels to synthetic test input.
// The distributed adapter does not receive the window handle or measurements.
use super::*;

#[link(name = "user32")]
extern "system" {
    fn PostMessageW(h: isize, m: u32, w: usize, l: isize) -> i32;
    fn IsZoomed(h: isize) -> i32;
    fn IsIconic(h: isize) -> i32;
}
// A physical cursor cannot reside on an inactive desktop. Its immediate
// WM_MOUSELEAVE would erase the test cursor before Iced processes the batch.
// Only the fixture's own window, and only during the synthetic input run.
type Proc = unsafe extern "system" fn(isize, u32, usize, isize, usize, usize) -> isize;
#[link(name = "comctl32")]
extern "system" {
    fn SetWindowSubclass(h: isize, proc: Proc, id: usize, data: usize) -> i32;
    fn RemoveWindowSubclass(h: isize, proc: Proc, id: usize) -> i32;
    fn DefSubclassProc(h: isize, m: u32, w: usize, l: isize) -> isize;
}
unsafe extern "system" fn fixture_mouse(
    h: isize,
    m: u32,
    w: usize,
    l: isize,
    _: usize,
    _: usize,
) -> isize {
    if m == 0x2a3 {
        return 0;
    }
    DefSubclassProc(h, m, w, l)
}
#[link(name = "kernel32")]
extern "system" {
    fn GetProcessTimes(
        process: isize,
        created: *mut u64,
        exit: *mut u64,
        kernel: *mut u64,
        user: *mut u64,
    ) -> i32;
}
fn cpu() -> u64 {
    let (mut c, mut e, mut k, mut u) = (0, 0, 0, 0);
    assert_ne!(
        unsafe { GetProcessTimes(-1, &mut c, &mut e, &mut k, &mut u) },
        0
    );
    k + u
}

pub struct Commands {
    hwnd: isize,
    style: u32,
    step: usize,
    targets: [isize; 4],
}
const RED: usize = 0;
const YELLOW: usize = 1;
const GREEN: usize = 2;
const HELP: usize = 3;

impl Commands {
    pub fn new() -> Self {
        Self {
            hwnd: 0,
            style: 0,
            step: 0,
            targets: [0; 4],
        }
    }
    pub fn spec(&self) -> Caption<Msg> {
        let mut roles = caption(1, false);
        if self.step == 2 {
            roles.maximize_or_restore = Send(Msg::Restore);
        }
        roles
    }
    fn click(&self, role: usize) {
        for (m, w) in [(0x200, 0), (0x201, 1), (0x202, 0)] {
            assert_ne!(
                unsafe { PostMessageW(self.hwnd, m, w, self.targets[role]) },
                0
            );
        }
    }
    pub fn update(&mut self, msg: Msg, log: &mut std::fs::File) -> Command<Msg> {
        writeln!(log, "step={} message={msg:?}", self.step).unwrap();
        match (self.step, msg) {
            (0, Msg::Handle(id)) => {
                self.hwnd = id as isize;
                self.style = unsafe { GetWindowLongW(self.hwnd, -16) } as u32;
                return Command::perform(
                    async {
                        // One bounded process-time sample after startup, no polling.
                        std::thread::sleep(std::time::Duration::from_millis(400));
                        let start = cpu();
                        std::thread::sleep(std::time::Duration::from_secs(2));
                        cpu() - start
                    },
                    Msg::Idle,
                );
            }
            (0, Msg::Idle(_)) => {
                return window::screenshot(|shot| {
                    let w = shot.size.width as isize;
                    let mut stats = [(0isize, 0isize, 0isize); 4];
                    for (i, p) in shot.bytes.chunks_exact(4).enumerate() {
                        for (s, c) in stats.iter_mut().zip([
                            [255, 95, 87],
                            [255, 189, 46],
                            [40, 200, 64],
                            [26, 88, 161],
                        ]) {
                            if p[..3] == c {
                                s.0 += i as isize % w;
                                s.1 += i as isize / w;
                                s.2 += 1;
                            }
                        }
                    }
                    Msg::Targets(stats.map(|(x, y, n)| {
                        assert!(n > 0);
                        (x / n) | ((y / n) << 16)
                    }))
                })
            }
            (0, Msg::Targets(t)) => {
                self.targets = t;
                assert_ne!(
                    unsafe { SetWindowSubclass(self.hwnd, fixture_mouse, 1, 0) },
                    0
                );
                self.click(HELP);
            }
            (0, Msg::Help) => {
                self.step = 1;
                self.click(GREEN);
            }
            (1, Msg::Max) => {
                self.step = 2;
                return Command::batch([window::maximize(true), window::fetch_id(Msg::Check)]);
            }
            (2, Msg::Check(_)) => {
                assert_ne!(unsafe { IsZoomed(self.hwnd) }, 0);
                self.click(GREEN);
            }
            (2, Msg::Restore) => {
                self.step = 3;
                return Command::batch([window::maximize(false), window::fetch_id(Msg::Check)]);
            }
            (3, Msg::Check(_)) => {
                assert_eq!(unsafe { IsZoomed(self.hwnd) }, 0);
                self.click(YELLOW);
            }
            (3, Msg::Min) => {
                self.step = 4;
                return Command::batch([window::minimize(true), window::fetch_id(Msg::Check)]);
            }
            (4, Msg::Check(_)) => {
                assert_ne!(unsafe { IsIconic(self.hwnd) }, 0);
                self.step = 5;
                return Command::batch([window::minimize(false), window::fetch_id(Msg::Check)]);
            }
            (5, Msg::Check(_)) => {
                assert_eq!(unsafe { IsIconic(self.hwnd) }, 0);
                self.click(RED);
            }
            (5, Msg::Close) => {
                self.step = 6;
                writeln!(log, "PASS host veto").unwrap();
                self.click(RED);
            }
            (6, Msg::Close) => {
                assert_eq!(unsafe { GetWindowLongW(self.hwnd, -16) } as u32, self.style);
                writeln!(log,"PASS help, maximize, restore, minimize, host veto and close with unchanged style").unwrap();
                assert_ne!(
                    unsafe { RemoveWindowSubclass(self.hwnd, fixture_mouse, 1) },
                    0
                );
                return window::close();
            }
            (_, unexpected) => panic!("unexpected command {unexpected:?}"),
        }
        Command::none()
    }
}
