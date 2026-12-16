#![cfg_attr(target_os = "none", no_std)]

extern crate alloc;
use alloc::{boxed::Box, rc::Rc, vec::Vec};
use core::{ffi::{c_char, CStr}, time::Duration};
use slint::{ComponentHandle, PhysicalSize, SharedString, VecModel};
use slint::platform::{self, Platform, PlatformError, WindowAdapter};
use slint::platform::software_renderer::{LineBufferProvider, MinimalSoftwareWindow, RepaintBufferType, Rgb565Pixel};

slint::include_modules!();

#[cfg(target_os = "none")]
mod esp {
    use core::alloc::{GlobalAlloc, Layout};

    extern "C" {
        fn m9_alloc(size: usize, align: usize) -> *mut u8;
        fn m9_free(ptr: *mut u8);
        fn abort() -> !;
    }
    struct Heap;
    unsafe impl GlobalAlloc for Heap {
        unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
            m9_alloc(layout.size(), layout.align())
        }
        unsafe fn dealloc(&self, ptr: *mut u8, _: Layout) { m9_free(ptr) }
    }
    #[global_allocator]
    static ALLOC: Heap = Heap;

    #[panic_handler]
    fn panic(_: &core::panic::PanicInfo) -> ! { unsafe { abort() } }
}

struct Panel(Rc<MinimalSoftwareWindow>);
impl Platform for Panel {
    fn create_window_adapter(&self) -> Result<Rc<dyn WindowAdapter>, PlatformError> {
        Ok(self.0.clone())
    }
    fn duration_since_start(&self) -> Duration {
        #[cfg(target_os = "none")]
        unsafe {
            extern "C" { fn esp_timer_get_time() -> i64; }
            Duration::from_micros(esp_timer_get_time() as u64)
        }
        #[cfg(not(target_os = "none"))]
        { Duration::ZERO }
    }
}

pub struct Display {
    window: Rc<MinimalSoftwareWindow>,
    ui: M9Window,
}

#[repr(C)]
pub struct Marker {
    x: i32,
    y: i32,
    flags: u32,
}

#[repr(C)]
pub struct Block {
    x: i32,
    y: i32,
    width: i32,
    height: i32,
    color: u32,
    radius: i32,
    border: i32,
    align: i32,
    font: i32,
    wrap: i32,
    label: *const c_char,
}

#[repr(C)]
pub struct Frame {
    mode: i32,
    selected: i32,
    grid_x: i32,
    grid_y: i32,
    heading: *const c_char,
    extra: *const c_char,
    name: *const c_char,
    radio: *const c_char,
    titles: [*const c_char; 6],
    details: [*const c_char; 6],
    buttons: [*const c_char; 4],
    subtitles: [*const c_char; 6],
    region: *const c_char,
    indicator: *const c_char,
    clock: *const c_char,
    messages: *const c_char,
    battery: *const c_char,
    battery_level: i32,
    charging: u32,
    sent_mask: u32,
    signal: [i32; 36],
    samples: u32,
    count: u32,
    markers: [Marker; 32],
    row_top: i32,
    row_height: i32,
    block_count: u32,
    blocks: *const Block,
    notice: *const c_char,
}

const _: () = assert!(core::mem::size_of::<Marker>() == 12);
#[cfg(target_pointer_width = "32")]
const _: () = assert!(core::mem::size_of::<Frame>() == 708);

#[cfg(target_pointer_width = "64")]
const _: () = assert!(core::mem::size_of::<Frame>() == 840);

// Owned by the display task for the lifetime of the firmware.
#[no_mangle]
pub extern "C" fn m9_create() -> *mut Display {
    let window = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    if platform::set_platform(Box::new(Panel(window.clone()))).is_err() {
        return core::ptr::null_mut();
    }
    let Ok(ui) = M9Window::new() else { return core::ptr::null_mut() };
    window.set_size(PhysicalSize::new(320, 240));
    if ui.show().is_err() { return core::ptr::null_mut(); }
    Box::into_raw(Box::new(Display { window, ui }))
}

type Writer = unsafe extern "C" fn(*mut core::ffi::c_void, u32, u32, *const Rgb565Pixel, u32);

struct Scanlines {
    target: *mut core::ffi::c_void,
    write: Writer,
    external_map: bool,
}
impl LineBufferProvider for Scanlines {
    type TargetPixel = Rgb565Pixel;
    fn process_line(&mut self, y: usize, range: core::ops::Range<usize>, draw: impl FnOnce(&mut [Rgb565Pixel])) {
        if self.external_map && (36..217).contains(&y) { return; }
        let mut line = [Rgb565Pixel::default(); 320];
        draw(&mut line[..range.len()]);
        unsafe { (self.write)(self.target, y as u32, range.start as u32, line.as_ptr(), range.len() as u32); }
    }
}

/// # Safety
/// Caller owns one non-reentrant display task. Frame strings are NUL-terminated
/// and the blocks array, target and synchronous writer live through this call.
#[no_mangle]
pub unsafe extern "C" fn m9_render(display: *mut Display, frame: *const Frame, target: *mut core::ffi::c_void, write: Writer) -> bool {
    if display.is_null() || frame.is_null() || target.is_null() { return false; }
    let display = &mut *display;
    let f = &*frame;
    let ui = &display.ui;
    let text = |p: *const c_char| -> SharedString {
        if p.is_null() { return SharedString::default(); }
        CStr::from_ptr(p).to_str().unwrap_or("?").into()
    };
    platform::update_timers_and_animations();
    ui.set_region(text(f.region));
    ui.set_indicator(text(f.indicator));
    ui.set_clock(text(f.clock));
    ui.set_messages(text(f.messages));
    ui.set_battery(text(f.battery));
    ui.set_battery_level(f.battery_level);
    ui.set_charging(f.charging != 0);
    ui.set_notice(text(f.notice));
    ui.set_mode(f.mode);
    ui.set_row_top(f.row_top);
    ui.set_row_height(f.row_height);
    let mut blocks = Vec::new();
    if f.block_count > 0 {
        if f.blocks.is_null() { return false; }
        for b in core::slice::from_raw_parts(f.blocks, f.block_count as usize) {
            blocks.push(WorkBlock {
                px: b.x, py: b.y, w: b.width, h: b.height,
                ink: slint::Color::from_argb_encoded(0xff000000 | b.color),
                radius: b.radius, border: b.border, align: b.align,
                face: b.font, multiline: b.wrap != 0, label: text(b.label),
            });
        }
    }
    ui.set_blocks(Rc::new(VecModel::from(blocks)).into());
    ui.set_selected(f.selected);
    ui.set_heading(text(f.heading));
    ui.set_extra(text(f.extra));
    ui.set_name(text(f.name));
    ui.set_radio(text(f.radio));
    ui.set_grid_x(f.grid_x);
    ui.set_grid_y(f.grid_y);
    ui.set_buttons(Rc::new(VecModel::from(f.buttons.map(text).to_vec())).into());
    let mut rows = Vec::new();
    for (i, title) in f.titles.iter().enumerate() {
        if title.is_null() { break; }
        let title = text(*title);
        rows.push(MenuEntry {
            // The active and bold faces omit Cyrillic. Retain Busy9px for those rows.
            ascii_title: title.is_ascii(),
            title,
            detail: text(f.details[i]),
            subtitle: text(f.subtitles[i]),
            sent: f.sent_mask & (1 << i) != 0,
        });
    }
    let bars: Vec<i32> = f.signal.iter().take(f.samples as usize)
        .map(|&rssi| ((rssi + 135) / 5).clamp(2, 18)).collect();
    ui.set_signal(Rc::new(VecModel::from(bars)).into());
    ui.set_items(Rc::new(VecModel::from(rows)).into());
    display.window.request_redraw();
    display.window.draw_if_needed(|renderer| {
        renderer.render_by_line(Scanlines { target, write, external_map: f.mode == 1 });
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    unsafe extern "C" fn copy_line(target: *mut core::ffi::c_void, y: u32, x: u32, src: *const Rgb565Pixel, len: u32) {
        assert!(y < 240 && x + len <= 320);
        core::ptr::copy_nonoverlapping(src, target.cast::<Rgb565Pixel>().add((320*y+x) as usize), len as usize);
    }

    #[test]
    fn repaint_pages_without_display_server() {
        // A reused home frame used to mask transitions that forgot to request a repaint.
        let display = m9_create();
        assert!(!display.is_null());
        let mut frame: Frame = unsafe { core::mem::zeroed() };
        let mut pixels = vec![Rgb565Pixel::default(); 320 * 240];
        unsafe {
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            let home = pixels.clone();
            frame.mode = 2;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert!(home != pixels);
            assert_ne!(pixels[126 * 320 + 160], pixels[126 * 320 + 171]);
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));

            frame = core::mem::zeroed();
            frame.mode = 3;
            frame.row_top = 37;
            frame.row_height = 36;
            frame.titles[0] = c"Nodes".as_ptr();
            frame.titles[1] = c"Север".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            let list = pixels.clone();
            frame.selected = 1;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_ne!(list[45 * 320 + 16], pixels[45 * 320 + 16]);
            assert_eq!(list[45 * 320 + 16], pixels[81 * 320 + 16]);
            // Catch a missing Cyrillic subset even if every letter becomes a box.
            let russian = pixels.clone();
            frame.titles[1] = c"Южный".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert!(russian != pixels);
            frame.mode = 5;
            frame.samples = 36;
            frame.signal.fill(-90);
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_ne!(pixels[210 * 320 + 302], pixels[210 * 320 + 307]);
            frame.mode = 6;
            frame.sent_mask = 1;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_ne!(pixels[120 * 320 + 305], pixels[120 * 320 + 20]);
            frame.mode = 7;
            frame.name = c"Встречаемся у моста".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_eq!(pixels[120 * 320 + 305], pixels[120 * 320 + 20]);
        }
    }
}
