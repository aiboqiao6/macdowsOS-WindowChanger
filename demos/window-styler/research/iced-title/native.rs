//! The desktop controller discovers real winit HWNDs. No adapter is loaded by this fixture.
use iced::{
    widget::{button, column, text, text_input},
    Element, Sandbox, Settings,
};
use std::io::Write;
use winit::{
    event::{Event, WindowEvent},
    event_loop::{ControlFlow, EventLoop},
    platform::windows::{WindowBuilderExtWindows, WindowExtWindows},
    window::{Window, WindowBuilder, WindowButtons},
};

#[derive(Clone, Debug)]
pub enum Msg {
    Edit(String),
    Apply,
}
struct DefaultFrame(String);
impl Sandbox for DefaultFrame {
    type Message = Msg;
    fn new() -> Self {
        Self("Sample text".into())
    }
    fn title(&self) -> String {
        "Iced default system title".into()
    }
    fn update(&mut self, msg: Msg) {
        match msg {
            Msg::Edit(value) => self.0 = value,
            Msg::Apply => self.0.push('!'),
        }
    }
    fn view(&self) -> Element<'_, Msg> {
        column![
            text("Document"),
            text_input("Text", &self.0).on_input(Msg::Edit),
            button("Apply").on_press(Msg::Apply)
        ]
        .spacing(12)
        .padding(18)
        .into()
    }
}
pub fn iced_window() {
    DefaultFrame::run(Settings::default()).unwrap()
}

#[repr(C)]
#[derive(Default)]
struct Rect {
    left: i32,
    top: i32,
    right: i32,
    bottom: i32,
}
#[link(name = "user32")]
extern "system" {
    fn RegisterWindowMessageW(key: *const u16) -> u32;
    fn GetMenu(h: isize) -> isize;
    fn GetMenuItemID(bar: isize, index: i32) -> u32;
    fn GetMenuState(bar: isize, id: u32, flags: u32) -> u32;
    fn GetMenuItemCount(bar: isize) -> i32;
    fn GetWindowRect(h: isize, r: *mut Rect) -> i32;
    fn GetMenuItemRect(h: isize, bar: isize, index: u32, r: *mut Rect) -> i32;
    fn GetDpiForWindow(h: isize) -> u32;
    fn GetSystemMetricsForDpi(metric: i32, dpi: u32) -> i32;
    fn GetPropW(h: isize, name: *const u16) -> isize;
    fn SendMessageW(h: isize, msg: u32, w: usize, l: isize) -> isize;
}
#[link(name = "dwmapi")]
extern "system" {
    fn DwmGetWindowAttribute(h: isize, attribute: u32, value: *mut Rect, size: u32) -> i32;
}
fn prop(h: isize, key: &str) -> isize {
    let name: Vec<_> = format!("Macdows.WindowStyler.{key}")
        .encode_utf16()
        .chain([0])
        .collect();
    unsafe { GetPropW(h, name.as_ptr()) }
}
fn check(log: &mut std::fs::File, window: &Window, label: &str, ids: &[u32]) {
    let h = window.hwnd();
    writeln!(
        log,
        "{} client={:?} origin={:?} outer={:?} resizable={}",
        label,
        window.inner_size(),
        window.inner_position(),
        window.outer_size(),
        window.is_resizable()
    )
    .unwrap();
    unsafe {
        let menu = GetMenu(h);
        let style = super::GetWindowLongW(h, -16) as u32;
        let inline = prop(h, "Inline.v4");
        let pending = prop(h, "OriginalTitle.v1");
        let phase = prop(h, "AttachTiming.v1");
        let count = GetMenuItemCount(menu);
        let items: Vec<_> = (0..count).map(|i| GetMenuItemID(menu, i)).collect();
        writeln!(log,"{label}: style={style:x} inline={inline} pending={pending} timing={phase} items={items:x?}").unwrap();
        if !ids.is_empty() {
            for (id, mask) in [(0xefa1, 0x20000), (0xefa2, 0x10000)] {
                let state = GetMenuState(menu, id, 0);
                writeln!(log, "slot={id:x} value={state:x}").unwrap();
                assert_ne!(state, u32::MAX);
                assert_eq!(state & 3 == 0, style & mask != 0);
            }
        }
        assert_eq!(items, ids);
        assert_eq!(phase, 1);
        if ids.is_empty() {
            assert_eq!((menu, inline, pending), (0, 0, 2));
            return;
        }
        assert_eq!((style & 0xc00000, inline, pending), (0x800000, 301, 0));
        let mut outer = Rect::default();
        let mut visible = Rect::default();
        assert_eq!(
            DwmGetWindowAttribute(h, 9, &mut visible, std::mem::size_of::<Rect>() as u32),
            0
        );
        let key: Vec<_> = "Macdows.WindowStyler.Diagnostics.v1"
            .encode_utf16()
            .chain([0])
            .collect();
        let msg = RegisterWindowMessageW(key.as_ptr());
        assert_ne!(msg, 0);
        let centers = [0, 1, 2].map(|i| SendMessageW(h, msg, 16, i) as i32 - visible.left);
        let dpi = GetDpiForWindow(h) as i32;
        writeln!(log, "centers={centers:?}").unwrap();
        assert_eq!(centers, [18, 38, 58].map(|x| (x * dpi + 48) / 96));
        let point = ((visible.left + 1) & 0xffff) | (((visible.top + visible.bottom) / 2) << 16);
        let edge = SendMessageW(h, 0x84, 0, point as isize);
        assert_eq!((10..=17).contains(&edge), window.is_resizable());
        let mut first = Rect::default();
        assert_ne!(GetWindowRect(h, &mut outer), 0);
        assert_ne!(GetMenuItemRect(h, menu, 0, &mut first), 0);
        assert!(
            first.right > first.left
                && first.left >= outer.left
                && first.left - outer.left <= GetSystemMetricsForDpi(54, GetDpiForWindow(h))
        );
    }
}
pub fn windows() {
    let mut log = std::fs::File::create(std::env::var_os("WC_WINIT_LOG").unwrap()).unwrap();
    let events = EventLoop::new();
    let main = WindowBuilder::new()
        .with_title("winit workspace")
        .with_inner_size(winit::dpi::PhysicalSize::new(760, 440))
        .build(&events)
        .unwrap();
    let all = &[0xefa0, 0xefa1, 0xefa2, 0xefa3];
    check(&mut log, &main, "first show", all);
    let child = WindowBuilder::new()
        .with_title("Settings")
        .with_inner_size(winit::dpi::PhysicalSize::new(510, 310))
        .with_owner_window(main.hwnd())
        .with_resizable(false)
        .build(&events)
        .unwrap();
    check(&mut log, &child, "fixed with maximize", all);
    child.set_enabled_buttons(WindowButtons::CLOSE);
    check(&mut log, &child, "owned", all);
    assert_eq!(unsafe { super::GetParent(child.hwnd()) }, main.hwnd());
    main.set_inner_size(winit::dpi::PhysicalSize::new(712, 392));
    child.set_inner_size(winit::dpi::PhysicalSize::new(512, 320));
    check(&mut log, &main, "resized", all);
    check(&mut log, &child, "fixed request", all);
    assert_eq!(main.inner_size(), winit::dpi::PhysicalSize::new(712, 392));
    assert_eq!(child.inner_size(), winit::dpi::PhysicalSize::new(512, 320));
    child.set_resizable(true);
    check(&mut log, &child, "allow sizing", all);
    child.set_resizable(false);
    check(&mut log, &child, "deny sizing", all);
    assert_eq!(child.inner_size(), winit::dpi::PhysicalSize::new(512, 320));
    let custom = WindowBuilder::new()
        .with_title("Custom")
        .with_inner_size(winit::dpi::PhysicalSize::new(650, 400))
        .with_decorations(false)
        .build(&events)
        .unwrap();
    check(&mut log, &custom, "frameless first show", &[]);
    custom.set_decorations(true);
    check(&mut log, &custom, "client to system", all);
    let decorated_size = custom.inner_size();
    unsafe {
        let h = custom.hwnd();
        SendMessageW(h, 0x211, 0, 0);
        SendMessageW(h, 0x11f, 0x8000efa0, GetMenu(h));
        custom.set_decorations(false);
        SendMessageW(h, 0x11f, 0xffff0000, 0);
        SendMessageW(h, 0x212, 0, 0);
        SendMessageW(h, 0x111, 0xefa0, 0);
    }
    check(&mut log, &custom, "system to client during selection", &[]);
    // Keep it live for the same restore request as the other windows.
    custom.set_decorations(true);
    check(&mut log, &custom, "second system frame", all);
    for decorated in [false, true] {
        custom.set_minimized(true);
        assert_eq!(custom.is_minimized(), Some(true));
        custom.set_decorations(decorated);
        custom.set_minimized(false);
        assert_eq!(custom.is_minimized(), Some(false));
        if decorated {
            check(&mut log, &custom, "restored system", all);
        } else {
            check(&mut log, &custom, "restored client", &[]);
        }
    }
    assert_eq!(decorated_size, custom.inner_size());
    main.set_fullscreen(Some(winit::window::Fullscreen::Borderless(None)));
    check(&mut log, &main, "fullscreen", &[]);
    main.set_fullscreen(None);
    check(&mut log, &main, "return from fullscreen", all);
    main.set_enabled_buttons(WindowButtons::CLOSE | WindowButtons::MINIMIZE);
    check(&mut log, &main, "red yellow", all);
    main.set_enabled_buttons(WindowButtons::CLOSE | WindowButtons::MAXIMIZE);
    check(&mut log, &main, "red green", all);
    main.set_enabled_buttons(WindowButtons::all());
    main.set_title("Updated document");
    unsafe {
        SendMessageW(main.hwnd(), 0x31a, 0, 0);
    }
    check(&mut log, &main, "theme and title", all);
    child.set_enabled_buttons(WindowButtons::empty());
    unsafe {
        assert_ne!(GetMenuState(GetMenu(child.hwnd()), 0xefa0, 0) & 3, 0);
    }
    child.set_enabled_buttons(WindowButtons::CLOSE);
    unsafe {
        let h = child.hwnd();
        assert_eq!(GetMenuState(GetMenu(h), 0xefa0, 0) & 3, 0);
        SendMessageW(h, 0x211, 0, 0);
        SendMessageW(h, 0x11f, 0x8000efa0, GetMenu(h));
        SendMessageW(h, 0x11f, 0xffff0000, 0);
        SendMessageW(h, 0x212, 0, 0);
        SendMessageW(h, 0x111, 0xefa0, 0);
    }
    let mut vetoed = false;
    events.run(move |event, _, flow| {
        *flow = ControlFlow::Wait;
        if let Event::WindowEvent {
            window_id,
            event: WindowEvent::CloseRequested,
            ..
        } = event
        {
            if window_id == child.id() && !vetoed {
                vetoed = true;
                check(&mut log, &child, "child close veto", all);
                check(&mut log, &main, "owner unchanged", all);
                check(&mut log, &custom, "independent frame", all);
                writeln!(log, "PASS").unwrap();
            } else {
                *flow = ControlFlow::Exit;
            }
        }
    })
}
