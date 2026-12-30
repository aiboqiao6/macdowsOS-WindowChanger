mod check;
mod native;
mod commands;
#[path = "../../iced_title.rs"]
mod iced_title;
use iced::widget::{button, column, mouse_area, row, text, text_input, Space};
use iced::{
    window, Alignment, Application, Color, Command, Element, Length, Settings, Subscription, Theme,
};
use iced_title::{
    slots,
    Action::{Absent, Disabled, Send},
    Caption,
};
use std::io::Write;

#[derive(Clone, Debug, PartialEq)]
enum Msg {
    Close,
    Min,
    Max,
    Restore,
    Help,
    Drag,
    Edit(String),
    Handle(u64),
    HandleForChild(u64),
    Capture,
    Shot([usize; 4], u32, bool),
    ChildDone(bool),
    Idle(u64),
    Targets([isize; 4]),
    Check(u64),
}

fn caption(revision: u64, child: bool) -> Caption<Msg> {
    Caption {
        revision,
        close: Send(Msg::Close),
        minimize: if child { Absent } else { Send(Msg::Min) },
        maximize_or_restore: if child { Absent } else { Send(Msg::Max) },
    }
}

// Distinctive color lets the framework screenshot detect stale originals.
struct HelpStyle;
impl button::StyleSheet for HelpStyle {
    type Style = Theme;
    fn active(&self, _: &Theme) -> button::Appearance {
        button::Appearance {
            background: Some(Color::from_rgb8(26, 88, 161).into()),
            ..Default::default()
        }
    }
}
struct Stock;
impl button::StyleSheet for Stock {
    type Style = Theme;
    fn active(&self, _: &Theme) -> button::Appearance {
        button::Appearance {
            background: Some(Color::from_rgb8(151, 40, 199).into()),
            ..Default::default()
        }
    }
}

fn title(spec: Option<Caption<Msg>>, child: bool, value: &str) -> Element<'_, Msg> {
    let [leading, trailing] = slots(spec, || {
        let key = |name: &'static str, msg| {
            button(text(name))
                .style(iced::theme::Button::Custom(Box::new(Stock)))
                .on_press(msg)
        };
        let mut original = row![];
        if !child {
            original = original
                .push(key("Min", Msg::Min))
                .push(key("Max", Msg::Max));
        }
        original.push(key("Close", Msg::Close)).into()
    });
    row![
        leading,
        button(text("Help"))
            .style(iced::theme::Button::Custom(Box::new(HelpStyle)))
            .on_press(Msg::Help),
        text_input("Title filter", value)
            .on_input(Msg::Edit)
            .width(116),
        mouse_area(Space::new(Length::Fill, Length::Fill)).on_press(Msg::Drag),
        trailing
    ]
    .align_items(Alignment::Center)
    .height(40)
    .width(Length::Fill)
    .into()
}

#[link(name = "user32")]
extern "system" {
    fn GetParent(window: isize) -> isize;
    fn GetWindowLongW(window: isize, index: i32) -> i32;
}
struct App {
    parent: usize,
    commands: Option<commands::Commands>,
    phase: u8,
    waiting: bool,
    input: String,
    log: std::fs::File,
}
impl App {
    fn child(&self) -> bool {
        self.parent != 0
    }
    fn record(&mut self, line: String) {
        writeln!(self.log, "{line}").unwrap();
        self.log.flush().unwrap();
    }
}

impl Application for App {
    type Executor = iced::executor::Default;
    type Theme = Theme;
    type Message = Msg;
    type Flags = usize;
    fn new(parent: usize) -> (Self, Command<Msg>) {
        let commands = std::env::args()
            .nth(1)
            .filter(|s| s == "--input")
            .map(|_| commands::Commands::new());
        let log = std::fs::File::create(if commands.is_some() {
            "commands.log"
        } else if parent == 0 {
            "main.log"
        } else {
            "child.log"
        })
        .unwrap();
        (
            Self {
                parent,
                commands,
                phase: 0,
                waiting: true,
                input: "Filter".into(),
                log,
            },
            window::fetch_id(Msg::Handle),
        )
    }
    fn title(&self) -> String {
        "Iced title layout fixture".into()
    }
    fn theme(&self) -> Theme {
        if self.phase == 0 {
            Theme::Light
        } else {
            Theme::Dark
        }
    }
    fn view(&self) -> Element<'_, Msg> {
        let spec = (self.phase != 2).then(|| {
            self.commands.as_ref().map_or_else(
                || caption(self.phase as u64, self.child()),
                commands::Commands::spec,
            )
        });
        column![title(spec, self.child(), &self.input), text("Body")].into()
    }
    // Only the fixture requests a single post-draw sample per transition.
    fn subscription(&self) -> Subscription<Msg> {
        if self.commands.is_some() {
            return iced::subscription::events_with(|event, status| {
                if matches!(event, iced::Event::Mouse(_)) {
                    let mut file = std::fs::OpenOptions::new()
                        .create(true)
                        .append(true)
                        .open("events.log")
                        .unwrap();
                    writeln!(file, "{event:?} {status:?}").unwrap();
                }
                None
            });
        }
        if self.waiting {
            Subscription::none()
        } else {
            window::frames().map(|_| Msg::Capture)
        }
    }
    fn update(&mut self, msg: Msg) -> Command<Msg> {
        if let Some(commands) = &mut self.commands {
            return commands.update(msg, &mut self.log);
        }
        match msg {
            Msg::Handle(id) => {
                let style = unsafe { GetWindowLongW(id as isize, -16) } as u32;
                assert_eq!(unsafe { GetParent(id as isize) } as usize, self.parent);
                assert_eq!(style & 0x40000000 != 0, self.child());
                self.record(format!(
                    "parent={} child={} style={style:x}",
                    self.parent,
                    self.child()
                ));
                self.waiting = false;
            }
            Msg::Capture if !self.waiting => {
                self.waiting = true;
                let logical_width = if self.child() { 400. } else { 720. };
                return window::screenshot(move |shot| {
                    let w = shot.size.width;
                    let mut counts = [0usize; 4];
                    let mut first = w;
                    for (n, p) in shot.bytes.chunks_exact(4).enumerate() {
                        for (i, c) in [[255, 95, 87], [255, 189, 46], [40, 200, 64], [151, 40, 199]]
                            .iter()
                            .enumerate()
                        {
                            if p[..3] == *c {
                                counts[i] += 1;
                                if i == 0 {
                                    first = first.min(n as u32 % w);
                                }
                            }
                        }
                    }
                    if counts[0] > 0 {
                        let inset = 12. * w as f32 / logical_width;
                        assert!((first as f32 - inset).abs() <= 1.5);
                    }
                    Msg::Shot(
                        counts,
                        first,
                        shot.bytes.last_chunk::<4>().unwrap()[0] < 128,
                    )
                });
            }
            Msg::Shot(pixels, first, dark) => {
                self.record(format!(
                    "phase={} pixels={pixels:?} red-left={first} dark={dark}",
                    self.phase
                ));
                let visible = pixels.map(|n| n > 0);
                assert_eq!(dark, self.phase != 0);
                if self.phase == 2 {
                    assert_eq!(visible, [false, false, false, true]);
                } else {
                    assert_eq!(visible, [true, !self.child(), !self.child(), false]);
                    assert!(first > 0);
                }
                self.phase += 1;
                if self.phase == 4 {
                    self.record("PASS renderer transitions".into());
                    if self.child() {
                        return window::close();
                    }
                    return window::fetch_id(Msg::HandleForChild);
                }
                self.waiting = false;
            }
            Msg::HandleForChild(id) => {
                return Command::perform(
                    async move {
                        use std::os::windows::process::CommandExt;
                        std::process::Command::new(std::env::current_exe().unwrap())
                            .arg("--child")
                            .arg(id.to_string())
                            .creation_flags(0x08000000)
                            .status()
                            .is_ok_and(|s| s.success())
                    },
                    Msg::ChildDone,
                );
            }
            Msg::ChildDone(ok) => {
                assert!(ok);
                self.record("PASS child closed independently".into());
                return window::close();
            }
            Msg::Edit(value) => self.input = value,
            Msg::Drag => return window::drag(),
            Msg::Close => return window::close(),
            Msg::Min => return window::minimize(true),
            Msg::Max => return window::maximize(true),
            Msg::Restore => return window::maximize(false),
            _ => {}
        }
        Command::none()
    }
}

fn main() {
    let args: Vec<_> = std::env::args().collect();
    let parent = match args.get(1).map(String::as_str) {
        Some("--system") => return native::iced_window(),
        Some("--winit") => return native::windows(),
        Some("--live" | "--input") => 0,
        Some("--child") => args[2].parse::<usize>().unwrap(),
        _ => return check::run(),
    };
    let mut settings = Settings::with_flags(parent);
    settings.window.decorations = false;
    settings.window.size = if parent == 0 { (720, 360) } else { (400, 180) };
    if parent != 0 {
        let mut handle = raw_window_handle::Win32WindowHandle::empty();
        handle.hwnd = parent as *mut _;
        settings.window.platform_specific.parent =
            Some(raw_window_handle::RawWindowHandle::Win32(handle));
    }
    App::run(settings).unwrap();
}
