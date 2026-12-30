//! Iced 0.10, with the "advanced" feature. Use the two elements as the
//! first and last child of the existing full-width, unpadded title Row.
//! Business controls and the drag handle stay between them, at stable indices.
use iced::advanced::{
    layout, renderer,
    widget::{tree, Tree},
    Clipboard, Layout, Shell, Widget,
};
use iced::widget::{button, Row};
use iced::{
    event, mouse, touch, window, Color, Element, Event, Length, Rectangle, Renderer, Theme,
};

#[derive(Clone, PartialEq)]
pub enum Action<M> {
    Absent,
    /// Host has positively identified this role and explicitly hidden it.
    /// Unlike an unknown close role, this permits a tool window without red.
    Hidden,
    Disabled,
    Send(M),
}

#[derive(Clone, PartialEq)]
pub struct Caption<M> {
    pub close: Action<M>,
    pub minimize: Action<M>,
    pub maximize_or_restore: Action<M>,
    /// Change with the host window, template, skin, direction or command
    /// owner. Keep stable for ordinary view reconstruction and text edits.
    pub revision: u64,
}

/// Pass None for stock mode or when the host cannot vouch for all roles.
/// The inactive slot has no extent, commands or input state. The fallback
/// builder is never run for a successful replacement.
pub fn slots<'a, M: Clone + PartialEq + 'static>(
    caption: Option<Caption<M>>,
    originals: impl FnOnce() -> Element<'a, M>,
) -> [Element<'a, M>; 2] {
    // An empty Row reconciles its children to zero. Space has the same
    // stateless tag as Row but would retain the retired buttons' trees.
    let empty = Row::new().into();
    let Some(spec) = caption.filter(|c| c.close != Action::Absent) else {
        return [empty, originals()];
    };
    [lamps(spec), empty]
}

/// Use only for a host-confirmed, exclusively painted title leaf. Supply
/// the original business actions and drag region in content. Wrapping both
/// modes keeps the painted leaf and the stateful lamp group at child zero,
/// so even a stateless leaf sharing Row's tag retires the old input tree.
pub fn painted_band<'a, M: Clone + PartialEq + 'static>(
    original: Element<'a, M>,
    caption: Option<Caption<M>>,
    content: impl FnOnce() -> Element<'a, M>,
) -> Element<'a, M> {
    let leaf = original.as_widget();
    let (Length::Fill, Length::Fixed(height)) = (leaf.width(), leaf.height()) else {
        return original;
    };
    if !height.is_finite() || height < DIAMETER || !leaf.children().is_empty() {
        return original;
    }
    let row = Row::new()
        .width(Length::Fill)
        .height(height)
        .align_items(iced::Alignment::Center);
    match caption.filter(|c| c.close != Action::Absent) {
        Some(spec) => row.push(lamps(spec)).push(content()).into(),
        None => row.push(original).into(),
    }
}

const DIAMETER: f32 = 12.;
const SLOT: f32 = 20.;

fn lamps<'a, M: Clone + PartialEq + 'static>(spec: Caption<M>) -> Element<'a, M> {
    let mut row = Row::new();
    let mut leading = 0.;
    for action in [&spec.close, &spec.minimize, &spec.maximize_or_restore] {
        let message = match action {
            Action::Absent | Action::Hidden => continue,
            Action::Disabled => None,
            Action::Send(m) => Some(m.clone()),
        };
        // Padding belongs to the group, outside every 20 DIP hit target.
        // A fully hidden group retains zero extent.
        leading = 8.;
        row = row.push(
            button(iced::widget::Space::new(DIAMETER, DIAMETER))
                .padding([0., (SLOT - DIAMETER) / 2.])
                .on_press_maybe(message),
        );
    }
    let row = row.padding([0., 0., 0., leading]);
    Element::new(Lamps { row, spec })
}

// Keep native buttons for layout and input. Draw each slot once so a
// focus change can never change the command or the shape of its hit area.
fn face(renderer: &mut Renderer, bounds: Rectangle, role: usize, enabled: bool, focused: bool, hot: bool, down: bool) {
    use iced::advanced::Renderer as _;
    let mut quad = |bounds: Rectangle, radius: f32, color: Color| {
        renderer.fill_quad(renderer::Quad {
            bounds, border_radius: radius.into(), border_width: 0., border_color: Color::TRANSPARENT,
        }, color);
    };
    let mut fill = if !enabled { Color::from_rgb8(150, 150, 150) }
        else if !focused { Color::from_rgb8(181, 181, 181) }
        else { [Color::from_rgb8(255,95,87), Color::from_rgb8(255,189,46), Color::from_rgb8(40,200,64)][role] };
    if enabled && down { fill = Color::from_rgb(fill.r * 0.773, fill.g * 0.773, fill.b * 0.773); }
    quad(bounds, DIAMETER / 2., fill);
    if !enabled || !(hot || down) { return; }
    let center = bounds.center();
    let mut line = |x: f32, y: f32, width: f32, height: f32| {
        quad(Rectangle { x: center.x + x - width / 2., y: center.y + y - height / 2., width, height },
             0.6, Color::from_rgb8(76, 63, 49));
    };
    if role == 0 {
        for i in -3..=3 {
            let d = i as f32;
            line(d, d, 1.55, 1.55);
            if i != 0 { line(d, -d, 1.55, 1.55); }
        }
    } else {
        line(0., 0., 7., 1.3);
        if role == 2 { line(0., 0., 1.3, 7.); }
    }
}

struct Lamps<M: 'static> {
    row: Row<'static, M>,
    spec: Caption<M>,
}

#[derive(PartialEq, Clone, Copy)]
enum Pointer {
    Mouse,
    Touch(touch::Finger),
}

struct Press<M> {
    spec: Caption<M>,
    owner: Option<Pointer>,
    focused: bool,
    position: Option<iced::Point>,
}

// Iced 0.10 reconciles Row children by index. A removed yellow button
// must never transfer its pressed state to green. Scope the reset to this
// group. All layout, rendering, hover and hit testing remain native.
impl<M: Clone + PartialEq + 'static> Widget<M, Renderer> for Lamps<M> {
    fn tag(&self) -> tree::Tag {
        tree::Tag::of::<Press<M>>()
    }
    fn state(&self) -> tree::State {
        tree::State::new(Press {
            spec: self.spec.clone(),
            owner: None,
            focused: true,
            position: None,
        })
    }
    fn children(&self) -> Vec<Tree> {
        self.row.children()
    }
    fn diff(&self, tree: &mut Tree) {
        if tree.state.downcast_ref::<Press<M>>().spec != self.spec {
            let press = tree.state.downcast_mut::<Press<M>>();
            press.spec = self.spec.clone();
            press.owner = None;
            press.position = None;
            tree.children = self.children();
        } else {
            self.row.diff(tree);
        }
    }
    fn width(&self) -> Length {
        Widget::width(&self.row)
    }
    fn height(&self) -> Length {
        Widget::height(&self.row)
    }
    fn layout(&self, renderer: &Renderer, limits: &layout::Limits) -> layout::Node {
        self.row.layout(renderer, limits)
    }
    fn draw(
        &self,
        tree: &Tree,
        renderer: &mut Renderer,
        _: &Theme,
        _: &renderer::Style,
        layout: Layout<'_>,
        cursor: mouse::Cursor,
        viewport: &Rectangle,
    ) {
        let press = tree.state.downcast_ref::<Press<M>>();
        let actions = [&self.spec.close, &self.spec.minimize, &self.spec.maximize_or_restore];
        let visible = actions.into_iter().enumerate().filter(|(_, a)| !matches!(a, Action::Absent | Action::Hidden));
        for (slot, (role, action)) in layout.children().zip(visible) {
            let bounds = slot.bounds();
            if bounds.intersection(viewport).is_none() { continue; }
            let pressed = press.owner.is_some() && press.position.is_some_and(|p| bounds.contains(p));
            if let Some(dot) = slot.children().next() {
                face(renderer, dot.bounds(), role, matches!(action, Action::Send(_)), press.focused, cursor.is_over(bounds), pressed);
            }
        }
    }
    fn mouse_interaction(
        &self,
        tree: &Tree,
        layout: Layout<'_>,
        cursor: mouse::Cursor,
        viewport: &Rectangle,
        renderer: &Renderer,
    ) -> mouse::Interaction {
        self.row
            .mouse_interaction(tree, layout, cursor, viewport, renderer)
    }
    fn on_event(
        &mut self,
        tree: &mut Tree,
        event: Event,
        layout: Layout<'_>,
        mut cursor: mouse::Cursor,
        renderer: &Renderer,
        clipboard: &mut dyn Clipboard,
        shell: &mut Shell<'_, M>,
        viewport: &Rectangle,
    ) -> event::Status {
        use event::Status::{Captured, Ignored};
        let press = tree.state.downcast_mut::<Press<M>>();
        if let Event::Window(ref window) = event {
            match window {
                window::Event::Focused => press.focused = true,
                window::Event::Unfocused => press.focused = false,
                _ => {}
            }
        }
        let mut down = None;
        match event {
            Event::Mouse(mouse::Event::ButtonPressed(mouse::Button::Left)) => {
                down = Some(Pointer::Mouse)
            }
            Event::Touch(touch::Event::FingerPressed { id, position }) => {
                cursor = mouse::Cursor::Available(position);
                down = Some(Pointer::Touch(id));
            }
            Event::Mouse(mouse::Event::ButtonReleased(mouse::Button::Left)) => {
                if press.owner != Some(Pointer::Mouse) {
                    return Ignored;
                }
                press.owner = None;
            }
            Event::Touch(touch::Event::FingerLifted { id, position }) => {
                if press.owner != Some(Pointer::Touch(id)) {
                    return Ignored;
                }
                cursor = mouse::Cursor::Available(position);
                press.owner = None;
            }
            Event::Touch(touch::Event::FingerLost { id, .. })
                if press.owner != Some(Pointer::Touch(id)) =>
            {
                return Ignored
            }
            Event::Window(
                window::Event::Unfocused
                | window::Event::Moved { .. }
                | window::Event::Resized { .. }
                | window::Event::CloseRequested,
            )
            | Event::Mouse(mouse::Event::CursorLeft)
            | Event::Touch(touch::Event::FingerLost { .. }) => {
                if press.owner.take().is_some() {
                    tree.children = self.children();
                }
                return Ignored;
            }
            _ => return Ignored,
        }
        if down.is_some() && press.owner.is_some() {
            // A new pointer cannot finish an earlier gesture.
            press.owner = None;
            tree.children = self.children();
            return Ignored;
        }
        let status = self.row.on_event(
            tree, event, layout, cursor, renderer, clipboard, shell, viewport,
        );
        if status == Captured && down.is_some() {
            let press = tree.state.downcast_mut::<Press<M>>();
            press.owner = down;
            press.position = cursor.position();
        }
        status
    }
}
