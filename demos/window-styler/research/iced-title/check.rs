// Inspection and synthetic input use the native layout results, exclusively in the fixture.
use super::*;
use iced::advanced::{layout, widget::Tree, Layout, Shell};
use iced::{mouse, touch, Event, Renderer, Size};

struct View {
    widget: Element<'static, Msg>,
    renderer: Renderer,
    tree: Tree,
    node: layout::Node,
}
impl View {
    fn new() -> Self {
        let widget = title(None, false, "Filter");
        let renderer = Renderer::TinySkia(iced_tiny_skia::Renderer::new(
            iced_tiny_skia::Backend::new(Default::default()),
        ));
        let tree = Tree::new(&widget);
        let node = widget.as_widget().layout(
            &renderer,
            &layout::Limits::new(Size::ZERO, Size::new(720., 40.)),
        );
        Self {
            widget,
            renderer,
            tree,
            node,
        }
    }
    fn set(&mut self, spec: Option<Caption<Msg>>, width: f32) {
        self.widget = title(spec, false, "Filter");
        self.tree.diff(&self.widget);
        self.node = self.widget.as_widget().layout(
            &self.renderer,
            &layout::Limits::new(Size::ZERO, Size::new(width, 40.)),
        );
    }
    fn point(&self, path: &[usize]) -> iced::Point {
        let mut l = Layout::new(&self.node);
        for i in path {
            l = l.children().nth(*i).unwrap();
        }
        l.bounds().center()
    }
    fn send(&mut self, event: Event, cursor: mouse::Cursor) -> Vec<Msg> {
        let mut out = Vec::new();
        let l = Layout::new(&self.node);
        self.widget.as_widget_mut().on_event(
            &mut self.tree,
            event,
            l,
            cursor,
            &self.renderer,
            &mut iced_core::clipboard::Null,
            &mut Shell::new(&mut out),
            &l.bounds(),
        );
        out
    }
    fn press(&mut self, path: &[usize], down: bool) -> Vec<Msg> {
        let pos = self.point(path);
        self.send(
            Event::Mouse(if down {
                mouse::Event::ButtonPressed(mouse::Button::Left)
            } else {
                mouse::Event::ButtonReleased(mouse::Button::Left)
            }),
            mouse::Cursor::Available(pos),
        )
    }
    fn click(&mut self, path: &[usize], msg: Msg) {
        assert!(self.press(path, true).is_empty());
        assert_eq!(self.press(path, false), [msg]);
    }
    fn input(&mut self) -> &mut text_input::State {
        self.tree.children[2].state.downcast_mut()
    }
    fn selected(&mut self) {
        assert!(self.input().is_focused());
        assert_eq!(
            self.input()
                .cursor()
                .selection(&text_input::Value::new("Filter")),
            Some((0, 6))
        );
    }
    fn lamps(&self, n: usize) {
        let root = Layout::new(&self.node);
        let all: Vec<_> = root.children().collect();
        assert_eq!(all.len(), 5);
        assert_eq!(all[0].children().count(), n);
        for (i, slot) in all[0].children().enumerate() {
            assert_eq!(slot.bounds().center().x - root.bounds().x, 18. + i as f32 * 20.);
            assert_eq!(slot.bounds().width, 20.);
            let face = slot.children().next().unwrap().bounds();
            assert_eq!(face.size(), Size::new(12., 12.));
            assert_eq!(slot.bounds().center(), face.center());
        }
        assert_eq!(
            all[0].children().next().unwrap().bounds().x,
            root.bounds().x + 8.
        );
        assert_eq!(all[4].bounds().width, 0.);
        assert!(all[0].bounds().width <= all[1].bounds().x);
        assert!(all[3].bounds().width > 0.);
        assert!(self.tree.children[4].children.is_empty());
    }
}

pub fn run() {
    let mut v = View::new();
    let base = caption(1, false);
    v.click(&[4, 2], Msg::Close);
    v.press(&[4, 2], true);
    let old = v.point(&[4, 2]);
    v.set(Some(base.clone()), 720.);
    v.lamps(3);
    assert!(v
        .send(
            Event::Mouse(mouse::Event::ButtonReleased(mouse::Button::Left)),
            mouse::Cursor::Available(old)
        )
        .is_empty());
    assert!(
        v.send(
            Event::Mouse(mouse::Event::ButtonPressed(mouse::Button::Left)),
            mouse::Cursor::Available(old)
        ) == [Msg::Drag]
    );
    assert!(v
        .send(
            Event::Mouse(mouse::Event::ButtonReleased(mouse::Button::Left)),
            mouse::Cursor::Available(old)
        )
        .is_empty());
    println!("PASS retired originals removed, former close area now belongs to native drag region");
    for (i, m) in [Msg::Close, Msg::Min, Msg::Max].into_iter().enumerate() {
        v.click(&[0, i], m);
    }
    v.click(&[1], Msg::Help);
    assert_eq!(v.press(&[3], true), [Msg::Drag]);
    v.press(&[3], false);
    println!("PASS original commands, help and drag");
    v.input().focus();
    v.input().select_all();
    v.set(Some(caption(2, false)), 440.);
    v.selected();
    v.lamps(3);
    v.set(None, 440.);
    v.selected();
    v.set(Some(base.clone()), 720.);
    v.selected();
    println!(
        "PASS text input focus and selection across skin change, width change, detach and remount"
    );
    v.press(&[0, 0], true);
    v.set(Some(base.clone()), 720.);
    assert_eq!(v.press(&[0, 0], false), [Msg::Close]);
    v.press(&[0, 0], true);
    v.set(Some(caption(3, false)), 720.);
    assert!(v.press(&[0, 0], false).is_empty());
    println!("PASS normal view refresh preserves a press, revision change cancels it");
    v.press(&[0, 1], true);
    let mut two = caption(3, false);
    two.minimize = Absent;
    v.set(Some(two), 720.);
    v.lamps(2);
    assert!(v.press(&[0, 1], false).is_empty());
    v.click(&[0, 1], Msg::Max);
    v.press(&[0, 1], true);
    let mut restore = caption(3, false);
    restore.minimize = Absent;
    restore.maximize_or_restore = Send(Msg::Restore);
    v.set(Some(restore), 720.);
    assert!(v.press(&[0, 1], false).is_empty());
    v.click(&[0, 1], Msg::Restore);
    println!("PASS role removal and command replacement reject stale releases");
    v.press(&[0, 0], true);
    let mut disabled = base.clone();
    disabled.close = Disabled;
    v.set(Some(disabled), 720.);
    assert!(v.press(&[0, 0], true).is_empty());
    assert!(v.press(&[0, 0], false).is_empty());
    v.set(Some(base.clone()), 720.);
    assert!(v.press(&[0, 0], false).is_empty());
    for e in [
        Event::Window(window::Event::Unfocused),
        Event::Window(window::Event::Moved { x: 10, y: 20 }),
        Event::Window(window::Event::Resized {
            width: 640,
            height: 320,
        }),
        Event::Mouse(mouse::Event::CursorLeft),
    ] {
        v.press(&[0, 0], true);
        v.send(e, mouse::Cursor::Unavailable);
        assert!(v.press(&[0, 0], false).is_empty());
    }
    println!("PASS disabled, loss of focus, move, resize and pointer cancellation");
    let position = v.point(&[0, 0]);
    let id = touch::Finger(17);
    let finger = |e| Event::Touch(e);
    v.send(
        finger(touch::Event::FingerPressed { id, position }),
        mouse::Cursor::Unavailable,
    );
    assert!(v
        .send(
            finger(touch::Event::FingerLifted {
                id: touch::Finger(18),
                position
            }),
            mouse::Cursor::Unavailable
        )
        .is_empty());
    assert!(v.press(&[0, 0], false).is_empty());
    assert_eq!(
        v.send(
            finger(touch::Event::FingerLifted { id, position }),
            mouse::Cursor::Unavailable
        ),
        [Msg::Close]
    );
    println!("PASS touch release belongs to its initiating finger");
    v.press(&[0, 0], true);
    let mut tool = base.clone();
    tool.close = iced_title::Action::Hidden;
    tool.maximize_or_restore = Absent;
    v.set(Some(tool.clone()), 720.);
    v.lamps(1);
    assert!(v.press(&[0, 0], false).is_empty());
    v.click(&[0, 0], Msg::Min);
    v.press(&[0, 0], true);
    tool.minimize = iced_title::Action::Hidden;
    v.set(Some(tool), 720.);
    for i in [0, 4] {
        assert_eq!(v.node.children()[i].bounds().width, 0.);
        assert!(v.tree.children[i].children.is_empty());
    }
    v.set(Some(base.clone()), 720.);
    v.lamps(3);
    assert!(v.press(&[0, 0], false).is_empty());
    v.click(&[1], Msg::Help);
    v.press(&[0, 0], true);
    println!("PASS confirmed hidden close, minimize only, all hidden and restored roles");
    let mut bad = base;
    bad.close = Absent;
    v.set(Some(bad), 720.);
    assert_eq!(v.node.children()[0].bounds().width, 0.);
    assert!(v.press(&[4, 2], false).is_empty());
    v.click(&[4, 2], Msg::Close);
    v.click(&[1], Msg::Help);
    println!("PASS incomplete role set keeps original commands without transferring a press");
    painted(&mut v);
}

struct Painted;
impl iced::advanced::Widget<Msg, Renderer> for Painted {
    fn width(&self) -> Length {
        Length::Fill
    }
    fn height(&self) -> Length {
        Length::Fixed(36.)
    }
    fn layout(&self, _: &Renderer, limits: &layout::Limits) -> layout::Node {
        layout::Node::new(
            limits
                .width(self.width())
                .height(self.height())
                .resolve(Size::ZERO),
        )
    }
    fn draw(
        &self,
        _: &Tree,
        renderer: &mut Renderer,
        _: &Theme,
        _: &iced::advanced::renderer::Style,
        area: Layout<'_>,
        _: mouse::Cursor,
        _: &iced::Rectangle,
    ) {
        use iced::advanced::Renderer as _;
        renderer.fill_quad(
            iced::advanced::renderer::Quad {
                bounds: area.bounds(),
                border_radius: 0.0.into(),
                border_width: 0.,
                border_color: Color::TRANSPARENT,
            },
            Color::from_rgb8(151, 40, 199),
        );
    }
    fn on_event(
        &mut self,
        _: &mut Tree,
        event: Event,
        area: Layout<'_>,
        cursor: mouse::Cursor,
        _: &Renderer,
        _: &mut dyn iced::advanced::Clipboard,
        shell: &mut Shell<'_, Msg>,
        _: &iced::Rectangle,
    ) -> iced::event::Status {
        if event == Event::Mouse(mouse::Event::ButtonPressed(mouse::Button::Left))
            && cursor.is_over(area.bounds())
        {
            shell.publish(Msg::Close);
            return iced::event::Status::Captured;
        }
        iced::event::Status::Ignored
    }
}

fn painted(v: &mut View) {
    let install = |v: &mut View, spec| {
        v.widget = iced_title::painted_band(Element::new(Painted), spec, || {
            row![
                button(text("Help")).on_press(Msg::Help),
                mouse_area(Space::new(Length::Fill, Length::Fill)).on_press(Msg::Drag)
            ]
            .width(Length::Fill)
            .into()
        });
        v.tree.diff(&v.widget);
        v.node = v.widget.as_widget().layout(
            &v.renderer,
            &layout::Limits::new(Size::ZERO, Size::new(400., 40.)),
        );
        assert_eq!(v.node.size(), Size::new(400., 36.));
    };
    install(v, None);
    assert_eq!(v.press(&[0], true), [Msg::Close]);
    install(v, Some(caption(1, false)));
    assert_eq!(
        v.node.children()[0].children()[0].bounds().x,
        v.node.bounds().x + 8.
    );
    v.click(&[0, 1], Msg::Min);
    v.click(&[0, 2], Msg::Max);
    v.click(&[1, 0], Msg::Help);
    assert_eq!(v.press(&[1, 1], true), [Msg::Drag]);
    v.press(&[0, 0], true);
    install(v, Some(caption(2, true)));
    assert_eq!(v.node.children()[0].children().len(), 1);
    assert!(v.press(&[0, 0], false).is_empty());
    v.click(&[0, 0], Msg::Close);
    v.press(&[0, 0], true);
    let mut tool = caption(2, true);
    tool.close = iced_title::Action::Hidden;
    tool.minimize = Send(Msg::Min);
    install(v, Some(tool));
    assert_eq!(v.node.children()[0].children().len(), 1);
    assert!(v.press(&[0, 0], false).is_empty());
    v.click(&[0, 0], Msg::Min);
    v.click(&[1, 0], Msg::Help);
    v.press(&[0, 0], true);
    install(v, None);
    assert_eq!(v.tree.children.len(), 1);
    assert!(v.tree.children[0].children.is_empty());
    assert!(v.press(&[0], false).is_empty());
    assert_eq!(v.press(&[0], true), [Msg::Close]);
    let embedded = row![button(text("Keep"))].width(Length::Fill).height(36);
    let _ = iced_title::painted_band(embedded.into(), Some(caption(1, false)), || panic!());
    println!("PASS painted title replacement, help, drag, child handoff and restoration");
}
