use tauri::{Emitter, Manager, WebviewUrl, WebviewWindow, WebviewWindowBuilder, WindowEvent};

// Check only the known fixture owner chain, before the first title commit.
#[tauri::command]
fn verify_creation(window: WebviewWindow) -> Result<(), String> {
    #[link(name = "user32")]
    extern "system" {
        fn GetWindow(hwnd: isize, cmd: u32) -> isize;
        fn GetWindowLongW(hwnd: isize, index: i32) -> u32;
    }
    let parent = match window.label() {
        "main" => 0,
        "editor" | "sheet" => {
            let label = if window.label() == "editor" { "main" } else { "editor" };
            window.get_webview_window(label).ok_or("missing owner")?
                .hwnd().map_err(|e| e.to_string())?.0 as isize
        }
        _ => return Err("unexpected window".into()),
    };
    let hwnd = window.hwnd().map_err(|e| e.to_string())?.0 as isize;
    let (owner, style) = unsafe { (GetWindow(hwnd, 4), GetWindowLongW(hwnd, -16)) };
    if owner != parent || style & 0x10000000 != 0 || window.is_decorated().map_err(|e| e.to_string())? {
        return Err(format!("owner={} hidden={} style={style:x}", owner == parent, style & 0x10000000 == 0));
    }
    println!("verified {} owner hidden undecorated", window.label());
    if parent != 0 {
        let app = window.app_handle().clone();
        let name = format!("title-destroyed-{}", window.label());
        window.on_window_event(move |event| {
            if matches!(event, WindowEvent::Destroyed) {
                let _ = app.emit(&name, ());
            }
        });
    }
    Ok(())
}

#[tauri::command]
async fn open_dialog(window: WebviewWindow) -> Result<(), String> {
    if window.label() != "main" {
        return Err("not owner".into());
    }
    let dialog = WebviewWindowBuilder::new(
        window.app_handle(),
        "dialog",
        WebviewUrl::App("index.html".into()),
    )
    .owner(&window)
    .map_err(|e| e.to_string())?
    .decorations(false)
    .maximizable(false)
    .minimizable(false)
    .visible(false)
    .title("Owned dialog")
    .build()
    .map_err(|e| e.to_string())?;
    dialog.on_window_event(move |event| {
        if matches!(event, WindowEvent::Destroyed) {
            let _ = window.emit("dialog-destroyed", ());
        }
    });
    Ok(())
}

#[tauri::command]
fn finish(window: WebviewWindow, result: String) {
    println!("{result}");
    if result.starts_with("FAIL ") {
        window.app_handle().exit(1);
        return;
    }
    window.destroy().expect("release test webview");
}

// Observe the HWND owned by this test webview only. No native layout
// adapter is linked into the fixture.
#[tauri::command]
fn frame_snapshot(window: tauri::Window, stage: String) -> Result<Vec<u32>, String> {
    use std::io::Write;
    #[link(name = "user32")]
    extern "system" {
        fn GetMenu(hwnd: isize) -> isize;
        fn GetPropW(hwnd: isize, key: *const u16) -> isize;
        fn GetWindow(hwnd: isize, cmd: u32) -> isize;
        fn GetClassNameW(hwnd: isize, name: *mut u16, n: i32) -> i32;
        fn GetWindowThreadProcessId(hwnd: isize, pid: *mut u32) -> u32;
        fn GetMenuItemCount(menu: isize) -> i32;
        fn GetMenuItemID(menu: isize, position: i32) -> u32;
        fn GetWindowLongW(hwnd: isize, index: i32) -> u32;
    }
    let file = std::env::var_os("TITLE_GRID_CHECK_LOG").ok_or("missing fixture log")?;
    let hwnd = window.hwnd().map_err(|e| e.to_string())?.0 as isize;
    let (style, ids) = unsafe {
        let menu = GetMenu(hwnd);
        let ids: Vec<_> = (0..GetMenuItemCount(menu))
            .map(|i| GetMenuItemID(menu, i))
            .collect();
        (GetWindowLongW(hwnd, -16), ids)
    };
    let property = |name| {
        let key: Vec<_> = format!("Macdows.WindowStyler.{name}\0")
            .encode_utf16()
            .collect();
        unsafe { GetPropW(hwnd, key.as_ptr()) }
    };
    let (mut views, mut child) = (Vec::new(), unsafe { GetWindow(hwnd, 5) });
    while child != 0 {
        let mut name = [0; 80];
        unsafe {
            let len = GetClassNameW(child, name.as_mut_ptr(), name.len() as i32);
            let local = GetWindowThreadProcessId(child, std::ptr::null_mut())
                == GetWindowThreadProcessId(hwnd, std::ptr::null_mut());
            views.push((String::from_utf16_lossy(&name[..len as usize]), local));
            child = GetWindow(child, 2);
        }
    }
    let mut log = std::fs::OpenOptions::new()
        .create(true)
        .append(true)
        .open(file)
        .map_err(|e| e.to_string())?;
    writeln!(log, "{} {} style={style:08x} menu={ids:?} prepare={} adapter={} inline={} pending={} children={views:?}",
        window.label(), stage, property("PendingShow.v1") != 0, property("Adapter.v1"),
        property("Inline.v4"), property("OriginalTitle.v1"))
        .map_err(|e| e.to_string())?;
    Ok(ids)
}

// Exercise the real menu loop only inside the owned test window.
#[tauri::command]
fn select_red(window: WebviewWindow) -> Result<(), String> {
    #[link(name = "user32")]
    extern "system" {
        fn GetMenu(hwnd: isize) -> isize;
        fn GetMenuItemID(menu: isize, position: i32) -> u32;
        fn PostMessageW(hwnd: isize, msg: u32, w: usize, l: isize) -> i32;
    }
    if window.label() != "dialog" || std::env::var_os("TITLE_GRID_CHECK_LOG").is_none() {
        return Err("not the test dialog".into());
    }
    let hwnd = window.hwnd().map_err(|e| e.to_string())?.0 as isize;
    unsafe {
        if GetMenuItemID(GetMenu(hwnd), 0) != 0xefa0 {
            return Err("no leading close".into());
        }
        // USER32 queues WM_COMMAND after the menu loop. Posting Escape
        // after Enter cancels that pending command before the host sees it.
        for (msg, key) in [(0x112, 0xf100), (0x100, 0x24), (0x100, 13)] {
            if PostMessageW(hwnd, msg, key, 0) == 0 {
                return Err("keyboard dispatch".into());
            }
        }
    }
    Ok(())
}

// Use real WRY siblings and the native muda menu, with no network content.
#[tauri::command]
async fn workspace(window: tauri::Window, action: String) -> Result<(), String> {
    use tauri::{
        menu::{Menu, MenuItem},
        webview::WebviewBuilder,
        LogicalPosition, LogicalSize,
    };
    if window.label() != "main" || std::env::var_os("TITLE_GRID_CHECK_LOG").is_none() {
        return Err("not the fixture".into());
    }
    let err = |e: tauri::Error| e.to_string();
    match action.as_str() {
        "add" => {
            window
                .add_child(
                    WebviewBuilder::new(
                        "pane",
                        WebviewUrl::External("about:blank".parse().unwrap()),
                    ),
                    LogicalPosition::new(400., 180.),
                    LogicalSize::new(200., 140.),
                )
                .map_err(err)?;
            let item = MenuItem::with_id(&window, "inspect", "&Inspect", true, None::<&str>)
                .map_err(err)?;
            let menu = Menu::with_items(&window, &[&item]).map_err(err)?;
            window.on_menu_event(|w, event| {
                if event.id().as_ref() == "inspect" {
                    let _ = w.emit("inspect-invoked", ());
                }
            });
            window.set_menu(menu).map_err(err)?;
        }
        "select" => {
            #[link(name = "user32")]
            extern "system" {
                fn PostMessageW(hwnd: isize, msg: u32, w: usize, l: isize) -> i32;
            }
            let hwnd = window.hwnd().map_err(err)?.0 as isize;
            // Ask USER32 for the original &Inspect mnemonic. End is not a
            // reliable way to select the last item on a multi-row menu.
            if unsafe { PostMessageW(hwnd, 0x112, 0xf100, b'i' as isize) } == 0 {
                return Err("menu dispatch".into());
            }
        }
        "remove" => {
            window
                .get_webview("pane")
                .ok_or("missing pane")?
                .close()
                .map_err(err)?;
            window.remove_menu().map_err(err)?;
        }
        _ => return Err("unknown action".into()),
    }
    Ok(())
}

fn main() {
    tauri::Builder::default()
        .invoke_handler(tauri::generate_handler![
            finish,
            verify_creation,
            open_dialog,
            frame_snapshot,
            select_red,
            workspace
        ])
        .run(tauri::generate_context!())
        .expect("Tauri title test");
}
