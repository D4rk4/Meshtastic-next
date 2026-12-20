#![cfg_attr(target_os = "none", no_std)]

extern crate alloc;
use alloc::{boxed::Box, rc::Rc};
use core::{ffi::{c_char, CStr}, time::Duration};
use slint::{ComponentHandle, Model, PhysicalSize, SharedString, VecModel};
use slint::platform::{self, Platform, PlatformError, WindowAdapter};
use slint::platform::software_renderer::{LineBufferProvider, MinimalSoftwareWindow, PremultipliedRgbaColor,
                                           RepaintBufferType, Rgb565Pixel, TargetPixel};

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

type Surface = Rc<MinimalSoftwareWindow>;
struct Panel(core::cell::RefCell<core::array::IntoIter<Surface, 2>>);
impl Platform for Panel {
    fn create_window_adapter(&self) -> Result<Rc<dyn WindowAdapter>, PlatformError> {
        self.0.borrow_mut().next().map(|w| w as Rc<dyn WindowAdapter>).ok_or(PlatformError::NoPlatform)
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
    window: Surface,
    ui: M9Window,
    tile: MenuTile,
    row_window: Surface,
    copy_row: CopyRow,
    items: Rc<VecModel<MenuEntry>>,
    buttons: Rc<VecModel<SharedString>>,
    signal: Rc<VecModel<i32>>,
    blocks: Rc<VecModel<WorkBlock>>,
    target: *mut core::ffi::c_void,
    writer: usize,
    red_line: Option<RedWriter>,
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
    history_caption: *const c_char,
    empty_caption: *const c_char,
    language: u32,
    bars: u32,
}

const _: () = assert!(core::mem::size_of::<Marker>() == 12);
#[cfg(target_pointer_width = "32")]
const _: () = assert!(core::mem::size_of::<Frame>() == 724);

#[cfg(target_pointer_width = "64")]
const _: () = assert!(core::mem::size_of::<Frame>() == 864);

// Owned by the display task for the lifetime of the firmware.
#[no_mangle]
pub extern "C" fn m9_create(copy_row: CopyRow, red_line: Option<RedWriter>) -> *mut Display {
    let window = MinimalSoftwareWindow::new(RepaintBufferType::ReusedBuffer);
    let row_window = MinimalSoftwareWindow::new(RepaintBufferType::NewBuffer);
    if platform::set_platform(Box::new(Panel([window.clone(), row_window.clone()].into_iter().into()))).is_err() {
        return core::ptr::null_mut();
    }
    let Ok(ui) = M9Window::new() else { return core::ptr::null_mut() };
    window.set_size(PhysicalSize::new(320, 240));
    if ui.show().is_err() { return core::ptr::null_mut(); }
    let Ok(tile) = MenuTile::new() else { return core::ptr::null_mut() };
    let items = Rc::new(VecModel::default());
    let buttons = Rc::new(VecModel::default());
    let signal = Rc::new(VecModel::default());
    let blocks = Rc::new(VecModel::default());
    ui.set_items(items.clone().into());
    ui.set_buttons(buttons.clone().into());
    ui.set_signal(signal.clone().into());
    ui.set_blocks(blocks.clone().into());
    row_window.set_size(PhysicalSize::new(320, 56));
    if tile.show().is_err() { return core::ptr::null_mut(); }
    Box::into_raw(Box::new(Display {
        window, ui, tile, row_window, copy_row, items, buttons, signal, blocks,
        target: core::ptr::null_mut(), writer: 0, red_line,
    }))
}

// Preserve RGB565 red precision until the entire monochrome line is composited.
#[derive(Clone, Copy)]
#[repr(transparent)]
struct Red(u8);
impl TargetPixel for Red {
    #[inline]
    fn from_rgb(r: u8, _: u8, _: u8) -> Self { Self(r >> 3) }
    #[inline]
    fn blend(&mut self, c: PremultipliedRgbaColor) {
        let scale = (255 - c.alpha as u16 + 4) >> 3;
        self.0 = ((self.0 as u16 * scale) >> 5) as u8 + (c.red >> 3);
    }
}
type RedWriter = unsafe extern "C" fn(*mut core::ffi::c_void, u32, *const u8);
type CopyRow = unsafe extern "C" fn(*mut core::ffi::c_void, u32, u32, u32);
type Writer = unsafe extern "C" fn(*mut core::ffi::c_void, u32, u32, *const Rgb565Pixel, u32);

struct RedLines {
    target: *mut core::ffi::c_void,
    write: RedWriter,
}
impl LineBufferProvider for RedLines {
    type TargetPixel = Red;
    fn process_line(&mut self, y: usize, range: core::ops::Range<usize>, draw: impl FnOnce(&mut [Red])) {
        #[repr(align(4))]
        struct Line([Red; 320]);
        let mut line = Line([Red(0); 320]);
        debug_assert_eq!(range, 0..320);
        draw(&mut line.0);
        unsafe { (self.write)(self.target, y as u32, line.0.as_ptr().cast()); }
    }
}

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

unsafe fn text<'a>(p: *const c_char) -> &'a str {
    if p.is_null() { "" } else { CStr::from_ptr(p).to_str().unwrap_or("?") }
}

fn assign<T: PartialEq>(current: &mut T, value: T) -> bool {
    if *current == value { return false; }
    *current = value;
    true
}

fn assign_text(current: &mut SharedString, value: &str) -> bool {
    if current.as_str() == value { return false; }
    *current = value.into();
    true
}

fn update_row<T: Clone + Default + 'static>(model: &VecModel<T>, index: usize, edit: impl FnOnce(&mut T) -> bool) -> bool {
    if let Some(mut row) = model.row_data(index) {
        if !edit(&mut row) { return false; }
        model.set_row_data(index, row);
    } else {
        let mut row = T::default();
        edit(&mut row);
        model.push(row);
    }
    true
}

fn truncate<T: Clone + 'static>(model: &VecModel<T>, len: usize) -> bool {
    let mut changed = false;
    while model.row_count() > len {
        model.remove(model.row_count() - 1);
        changed = true;
    }
    changed
}

fn signal_height(rssi: i32, empty_zero: bool) -> i32 {
    if empty_zero && rssi == 0 { 0 } else { ((rssi + 135) / 5).clamp(2, 18) }
}

#[derive(Default)]
struct Changes {
    rows: u8,
    readings: u8,
    chrome: bool,
    extra: bool,
}

impl Changes {
    fn mark_reading(&mut self, i: usize, nodes: bool, fixed: bool, row: &MenuEntry) {
        if nodes && !fixed && !row.subtitle.is_empty() { self.readings |= 1 << i; }
    }

    fn any(&self) -> bool { self.rows != 0 || self.chrome || self.extra }
}

unsafe fn update_label(row: &mut MenuEntry, f: &Frame, i: usize, title: &str) -> bool {
    let mut changed = assign_text(&mut row.title, title);
    changed |= assign_text(&mut row.subtitle, text(f.subtitles[i]));
    changed |= assign(&mut row.sent, f.sent_mask & (1 << i) != 0);
    changed |= assign(&mut row.selected, f.selected == i as i32);
    changed | assign(&mut row.ascii_title, title.is_ascii())
}

unsafe fn update_items(display: &Display, f: &Frame, changes: &mut Changes, node_list: bool) -> bool {
    let mut count = 0;
    for (i, &title) in f.titles.iter().enumerate() {
        if title.is_null() { break; }
        let strength = if node_list && i < f.samples as usize { signal_height(f.signal[i], true) } else { 0 };
        if update_row(&display.items, i, |row| {
            let fixed = update_label(row, f, i, text(title));
            changes.mark_reading(i, node_list, fixed, row);
            let detail = assign_text(&mut row.detail, text(f.details[i]));
            let bars = assign(&mut row.strength, strength);
            fixed || detail || bars
        }) { changes.rows |= 1 << i; }
        count += 1;
    }
    truncate(&display.items, count)
}

unsafe fn update_models(display: &Display, f: &Frame) -> Changes {
    let mut changes = Changes::default();
    let mut changed = false;
    let node_list = matches!((f.mode, f.grid_x), (3, 1 | 2));
    let samples = (f.samples as usize).min(f.signal.len());
    for (i, &button) in f.buttons.iter().enumerate() {
        changed |= update_row(&display.buttons, i, |row| assign_text(row, text(button)));
    }
    changed |= update_items(display, f, &mut changes, node_list);
    // The sample history belongs to Detail. Nodes have a strength field on each visible row.
    let samples = if f.mode == 5 { samples } else { 0 };
    for (i, &rssi) in f.signal.iter().take(samples).enumerate() {
        changed |= update_row(&display.signal, i, |row| assign(row, signal_height(rssi, false)));
    }
    changed |= truncate(&display.signal, samples);
    changes.chrome = changed | update_blocks(display, f);
    changes
}

unsafe fn update_blocks(display: &Display, f: &Frame) -> bool {
    let mut changed = false;
    let blocks = if f.block_count == 0 { &[][..] } else { core::slice::from_raw_parts(f.blocks, f.block_count as usize) };
    for (i, b) in blocks.iter().enumerate() {
        changed |= update_row(&display.blocks, i, |row| {
            let mut dirty = assign(&mut row.px, b.x);
            dirty |= assign(&mut row.py, b.y);
            dirty |= assign(&mut row.w, b.width);
            dirty |= assign(&mut row.h, b.height);
            dirty |= assign(&mut row.ink, slint::Color::from_argb_encoded(0xff000000 | b.color));
            dirty |= assign(&mut row.radius, b.radius);
            dirty |= assign(&mut row.border, b.border);
            dirty |= assign(&mut row.align, b.align);
            dirty |= assign(&mut row.face, b.font);
            dirty |= assign(&mut row.multiline, b.wrap != 0);
            dirty |= assign_text(&mut row.label, text(b.label));
            dirty
        });
    }
    changed | truncate(&display.blocks, blocks.len())
}

unsafe fn update_properties(ui: &M9Window, f: &Frame) -> bool {
    let mut changed = false;
    macro_rules! prop {
        ($get:ident, $set:ident, $value:expr) => {{
            let value = $value;
            if ui.$get() != value { ui.$set(value); changed = true; }
        }};
    }
    macro_rules! string_prop {
        ($get:ident, $set:ident, $value:expr) => {{
            let value = text($value);
            if ui.$get().as_str() != value { ui.$set(value.into()); changed = true; }
        }};
    }
    string_prop!(get_region, set_region, f.region);
    string_prop!(get_indicator, set_indicator, f.indicator);
    string_prop!(get_clock, set_clock, f.clock);
    string_prop!(get_messages, set_messages, f.messages);
    string_prop!(get_battery, set_battery, f.battery);
    string_prop!(get_notice, set_notice, f.notice);
    string_prop!(get_heading, set_heading, f.heading);
    string_prop!(get_extra, set_extra, f.extra);
    string_prop!(get_name, set_name, f.name);
    string_prop!(get_radio, set_radio, f.radio);
    prop!(get_battery_level, set_battery_level, f.battery_level);
    prop!(get_charging, set_charging, f.charging != 0);
    prop!(get_bars, set_bars, f.bars.min(5) as i32);
    prop!(get_international, set_international, f.language != 0);
    string_prop!(get_history_caption, set_history_caption, f.history_caption);
    string_prop!(get_empty_caption, set_empty_caption, f.empty_caption);
    prop!(get_mode, set_mode, f.mode);
    prop!(get_row_top, set_row_top, f.row_top);
    prop!(get_row_height, set_row_height, f.row_height);
    prop!(get_selected, set_selected, f.selected);
    prop!(get_grid_x, set_grid_x, f.grid_x);
    prop!(get_grid_y, set_grid_y, f.grid_y);
    changed
}

fn force_full_redraw(display: &Display, f: &Frame, target: *mut core::ffi::c_void, write: Writer) -> bool {
    // On icon-bearing pages, count signals that the external icon base must be repainted.
    display.ui.get_mode() != f.mode || display.target != target || display.writer != write as usize ||
        (matches!(f.mode, 0 | 3 | 4) && f.count != 0)
}

fn paint(display: &Display, f: &Frame, target: *mut core::ffi::c_void, write: Writer, force: bool) {
    display.window.draw_if_needed(|renderer| {
        if force { renderer.set_repaint_buffer_type(RepaintBufferType::NewBuffer); }
        if let Some(red_line) = display.red_line.filter(|_| force && !matches!(f.mode, 1 | 2)) {
            renderer.render_by_line(RedLines { target, write: red_line });
        } else {
            renderer.render_by_line(Scanlines { target, write, external_map: f.mode == 1 });
        }
        if force { renderer.set_repaint_buffer_type(RepaintBufferType::ReusedBuffer); }
    });
}

struct TileLines {
    target: *mut core::ffi::c_void,
    write: Writer,
    top: usize,
    pitch: usize,
    extra: bool,
    reading: bool,
}

impl LineBufferProvider for TileLines {
    type TargetPixel = Rgb565Pixel;
    fn process_line(&mut self, y: usize, range: core::ops::Range<usize>, draw: impl FnOnce(&mut [Rgb565Pixel])) {
        if y >= self.pitch + 20 || (y < 20 && !self.extra) || (self.reading && y >= 37) { return; }
        debug_assert_eq!(range, 0..320);
        let mut line = [Rgb565Pixel::default(); 320];
        draw(&mut line[..range.len()]);
        if y < 20 {
            unsafe { (self.write)(self.target, 16 + y as u32, 188, line[188..].as_ptr(), 126); }
        } else {
            let span = if self.reading { 184..305 } else { 0..320 };
            unsafe { (self.write)(self.target, (self.top + y - 20) as u32, span.start as u32,
                                  line[span.clone()].as_ptr(), span.len() as u32); }
        }
    }
}

struct Viewport {
    previous: [Option<MenuEntry>; 6],
    count: usize,
}

impl Viewport {
    fn capture(display: &Display, f: &Frame, force: bool) -> Option<Self> {
        let count = display.items.row_count();
        if force || f.mode != 3 || f.block_count != 0 || display.blocks.row_count() != 0 { return None; }
        if f.row_top != 37 || !matches!((f.row_height, count), (36, 1..=5) | (30, 1..=6)) { return None; }
        Some(Self { previous: core::array::from_fn(|i| display.items.row_data(i)), count })
    }

    fn fits(&self, display: &Display, f: &Frame) -> bool {
        if self.count != display.items.row_count() { return false; }
        // Only Tools uses the compact two-line layout. A normal subtitle needs 33 pixels.
        if f.row_height == 36 || f.grid_x == 3 { return true; }
        (0..self.count).all(|i| self.previous[i].as_ref().is_some_and(|r| r.subtitle.is_empty()) &&
            display.items.row_data(i).is_some_and(|r| r.subtitle.is_empty()))
    }

    fn repaint(&self, display: &Display, f: &Frame, mut changes: Changes, target: *mut core::ffi::c_void, write: Writer) -> bool {
        if changes.chrome || changes.rows == 0 || !self.fits(display, f) { return false; }
        self.scroll(display, f, &mut changes, target);
        if changes.rows == 0 { return false; }
        render_rows(display, f, changes, target, write);
        true
    }

    fn can_copy(&self, i: usize, f: &Frame) -> bool {
        // A former highlight also needs its left edge and icon background cleared.
        f.selected != i as i32 && self.previous[i].as_ref().is_some_and(|r| !r.selected)
    }

    fn scroll(&self, display: &Display, f: &Frame, changes: &mut Changes, target: *mut core::ffi::c_void) {
        // Copy only identical unselected rows, in the order that preserves unread sources.
        let pitch = f.row_height as u32;
        for up in [true, false] {
            let before = changes.rows;
            for k in 0..self.count - 1 {
                let i = if up { k } else { self.count - 1 - k };
                let source = if up { i + 1 } else { i - 1 };
                if changes.rows & (1 << i) == 0 || !self.can_copy(i, f) { continue; }
                if self.previous[source] != display.items.row_data(i) { continue; }
                let y = |row| f.row_top as u32 + row as u32 * pitch;
                unsafe { (display.copy_row)(target, y(source), y(i), pitch); }
                changes.rows &= !(1 << i);
            }
            if before != changes.rows { break; }
        }
    }
}

fn render_rows(display: &Display, f: &Frame, changes: Changes, target: *mut core::ffi::c_void, write: Writer) {
    let mut rows = changes.rows;
    let mut extra = changes.extra;
    let tile = &display.tile;
    tile.set_grid_x(f.grid_x);
    tile.set_pitch(f.row_height);
    tile.set_international(f.language != 0);
    while rows != 0 {
        let i = rows.trailing_zeros() as usize;
        rows &= rows - 1;
        let reading = changes.readings & (1 << i) != 0;
        let mut entry = display.items.row_data(i).unwrap();
        if reading { entry.title = SharedString::default(); }
        tile.set_entry(entry);
        tile.set_extra(if extra { display.ui.get_extra() } else { SharedString::default() });
        let pitch = f.row_height as usize;
        let top = f.row_top as usize + i * pitch;
        display.row_window.request_redraw();
        display.row_window.draw_if_needed(|renderer| {
            renderer.render_by_line(TileLines { target, write, top, pitch, extra, reading });
        });
        extra = false;
    }
}

unsafe fn sync_frame(display: &Display, f: &Frame, menu: bool) -> Changes {
    let ui = &display.ui;
    let mut changes = update_models(display, f);
    if menu {
        changes.extra = ui.get_extra().as_str() != text(f.extra);
        if changes.extra { ui.set_extra(text(f.extra).into()); }
        if ui.get_selected() != f.selected { ui.set_selected(f.selected); }
    }
    changes.chrome |= update_properties(ui, f);
    changes
}

/// # Safety
/// Caller owns one non-reentrant display task. Frame strings are NUL-terminated
/// and the blocks array, target and synchronous writer live through this call.
#[no_mangle]
pub unsafe extern "C" fn m9_render(display: *mut Display, frame: *const Frame, target: *mut core::ffi::c_void, write: Writer) -> bool {
    if display.is_null() || frame.is_null() || target.is_null() { return false; }
    let display = &mut *display;
    let f = &*frame;
    if f.block_count > 0 && f.blocks.is_null() { return false; }
    let force = force_full_redraw(display, f, target, write);
    platform::update_timers_and_animations();
    let viewport = Viewport::capture(display, f, force);
    let changes = sync_frame(display, f, viewport.is_some());
    let changed = changes.any();
    if viewport.is_some_and(|v| v.repaint(display, f, changes, target, write)) { return true; }
    // Tile updates also invalidate the full Slint scene. Leave it pending until it is needed.
    if !changed && !force { return true; }
    display.window.request_redraw();
    display.target = target;
    display.writer = write as usize;
    paint(display, f, target, write, force);
    true
}

/// # Safety
/// The host display thread must pass a live handle from m9_create exactly once, after its last frame.
#[cfg(not(target_os = "none"))]
#[no_mangle]
pub unsafe extern "C" fn m9_destroy(display: *mut Display) {
    let display = Box::from_raw(display);
    let _ = display.tile.hide();
    let _ = display.ui.hide();
}

#[cfg(test)]
mod tests {
    use super::*;
    use core::sync::atomic::{AtomicUsize, Ordering};
    // A fresh line must start at black even when the draw callback only touches a few pixels.
    #[test]
    fn sparse_scanline_clears_previous_ink() {
        unsafe extern "C" fn save(target: *mut core::ffi::c_void, y: u32, line: *const u8) {
            assert_eq!(y, 17);
            core::ptr::copy_nonoverlapping(line, target.cast::<u8>(), 320);
        }
        let mut output = [0xffu8; 320];
        let mut lines = RedLines { target: output.as_mut_ptr().cast(), write: save };
        lines.process_line(17, 0..320, |pixels| pixels.fill(Red::from_rgb(255, 0, 0)));
        assert_eq!(output, [31; 320]);
        lines.process_line(17, 0..320, |pixels| pixels[4] = Red::from_rgb(224, 0, 0));
        let mut expected = [0; 320];
        expected[4] = 28;
        assert_eq!(output, expected);
    }

    // A one-bit intermediate would round overlapping antialiased glyphs too early.
    #[test]
    fn monochrome_blending_matches_rgb565() {
        for r in 0..=255 {
            assert_eq!(Red::from_rgb(r, 255, 255).0, (Rgb565Pixel::from_rgb(r, 255, 255).0 >> 11) as u8);
        }
        for alpha in 0..=255 {
            for red in 0..=alpha {
                let color = PremultipliedRgbaColor { red, green: alpha, blue: alpha, alpha };
                for base in 0..32 {
                    let mut rgb = Rgb565Pixel((base as u16) << 11 | 0x7ff);
                    let mut mono = Red(base);
                    rgb.blend(color);
                    mono.blend(color);
                    assert_eq!(mono.0, (rgb.0 >> 11) as u8);
                }
            }
        }
    }

    static COPIES: AtomicUsize = AtomicUsize::new(0);
    static WRITES: AtomicUsize = AtomicUsize::new(0);
    unsafe extern "C" fn copy_line(target: *mut core::ffi::c_void, y: u32, x: u32, src: *const Rgb565Pixel, len: u32) {
        WRITES.fetch_add(1, Ordering::Relaxed);
        record_line(target, y, x, src, len);
    }

    unsafe extern "C" fn record_line(target: *mut core::ffi::c_void, y: u32, x: u32, src: *const Rgb565Pixel, len: u32) {
        assert!(y < 240 && x + len <= 320);
        core::ptr::copy_nonoverlapping(src, target.cast::<Rgb565Pixel>().add((320*y+x) as usize), len as usize);
    }

    fn icon(pixels: &mut [Rgb565Pixel], y: usize, shape: usize) {
        for dy in 0..12 {
            for dx in 0..12 {
                if (dx + shape * dy) % 3 == 0 {
                    pixels[(y + dy) * 320 + 11 + dx] = Rgb565Pixel(0x1234);
                }
            }
        }
    }

    unsafe fn compare_full(display: *mut Display, frame: &mut Frame, pixels: &mut [Rgb565Pixel], image: Option<(usize, usize)>) {
        let expected = pixels.to_vec();
        frame.count = 1;
        assert!(m9_render(display, frame, pixels.as_mut_ptr().cast(), copy_line));
        if let Some((y, shape)) = image { icon(pixels, y, shape); }
        frame.count = 0;
        assert_eq!(pixels, expected);
    }

    struct Random(u64);
    impl Random {
        fn next(&mut self, bound: u32) -> u32 {
            self.0 ^= self.0 << 13;
            self.0 ^= self.0 >> 7;
            self.0 ^= self.0 << 17;
            (self.0 % u64::from(bound)) as u32
        }
    }

    fn phrase(random: &mut Random) -> *const c_char {
        let words = [c"", c"Back", c"Nodes", c"Ready", c"12:34", c"Sending...", c"Встречаемся у моста",
                     c"Север", c"Южный", c"Long text that wraps across the available space", c"99 / 220"];
        words[random.next(words.len() as u32) as usize].as_ptr()
    }

    fn rows(frame: &mut Frame, count: usize, random: &mut Random) {
        frame.titles.fill(core::ptr::null());
        frame.details.fill(core::ptr::null());
        frame.subtitles.fill(core::ptr::null());
        for i in 0..count {
            frame.titles[i] = phrase(random);
            frame.details[i] = phrase(random);
            frame.subtitles[i] = phrase(random);
        }
    }

    fn frame_for(mode: i32, blocks: &[Block; 6], random: &mut Random) -> Frame {
        let mut frame: Frame = unsafe { core::mem::zeroed() };
        frame.mode = mode;
        frame.heading = phrase(random);
        frame.extra = phrase(random);
        frame.name = phrase(random);
        frame.radio = phrase(random);
        frame.region = c"EU_868".as_ptr();
        frame.indicator = c"RX".as_ptr();
        frame.clock = c"12:34".as_ptr();
        frame.messages = c"MSG 3".as_ptr();
        frame.battery = c"78%".as_ptr();
        frame.battery_level = 78;
        frame.buttons = [c"Back".as_ptr(), c"Map".as_ptr(), c"Next".as_ptr(), c"Open".as_ptr()];
        frame.row_top = 37;
        frame.row_height = 30;
        frame.selected = 0;
        let count = match mode { 0 | 5 => 6, 3 => 4, 4 | 6 => 2, _ => 0 };
        rows(&mut frame, count, random);
        if mode == 4 {
            frame.blocks = blocks.as_ptr();
            frame.block_count = blocks.len() as u32;
        }
        if mode == 5 {
            frame.samples = 12;
            frame.signal.fill(-90);
        }
        frame
    }

    unsafe fn check_chaos_frame(display: *mut Display, frame: &Frame, pixels: &mut [Rgb565Pixel],
                                reference: &mut [Rgb565Pixel], image: Option<(usize, usize)>,
                                seed: u64, step: usize) {
        reference.fill(Rgb565Pixel(0x5a5a));
        let external_map = frame.mode == 1;
        if external_map {
            reference[36 * 320..217 * 320].copy_from_slice(&pixels[36 * 320..217 * 320]);
        }
        let window = &(*display).window;
        window.request_redraw();
        assert!(window.draw_if_needed(|renderer| {
            renderer.set_repaint_buffer_type(RepaintBufferType::NewBuffer);
            renderer.render_by_line(Scanlines { target: reference.as_mut_ptr().cast(), write: copy_line, external_map });
            renderer.set_repaint_buffer_type(RepaintBufferType::ReusedBuffer);
        }));
        if let Some((y, shape)) = image { icon(reference, y, shape); }
        if let Some((i, (actual, expected))) = pixels.iter().zip(reference.iter()).enumerate().find(|(_, (a, b))| a != b) {
            panic!("seed={seed:#x} mode={} step={step} pixel=({}, {}) partial={actual:?} full={expected:?}",
                   frame.mode, i % 320, i / 320);
        }

        // Rebuild Slint's partial cache after the reference repaint for the next action.
        window.request_redraw();
        assert!(window.draw_if_needed(|renderer| {
            renderer.render_by_line(Scanlines { target: pixels.as_mut_ptr().cast(), write: copy_line, external_map });
        }));
        if let Some((y, shape)) = image { icon(pixels, y, shape); }
        assert!(pixels == reference, "cache warm-up changed pixels: seed={seed:#x} mode={} step={step}", frame.mode);
    }

    unsafe fn chaos_tick(display: *mut Display, frame: &Frame, pixels: &mut [Rgb565Pixel],
                         reference: &mut [Rgb565Pixel], image: Option<(usize, usize)>, seed: u64, step: usize) -> usize {
        let map = if frame.mode == 1 { Some(pixels[36 * 320..217 * 320].to_vec()) } else { None };
        WRITES.store(0, Ordering::Relaxed);
        assert!(m9_render(display, frame, pixels.as_mut_ptr().cast(), copy_line));
        let writes = WRITES.load(Ordering::Relaxed);
        if let Some(map) = map {
            assert!(pixels[36 * 320..217 * 320] == map, "chart changed external map: seed={seed:#x} step={step}");
        }
        if let Some((y, shape)) = image { icon(pixels, y, shape); }
        check_chaos_frame(display, frame, pixels, reference, image, seed, step);
        writes
    }

    unsafe fn randomized_screens(display: *mut Display, pixels: &mut [Rgb565Pixel]) {
        const SEEDS: [u64; 4] = [0x51_17_2026, 0xdec0_de01, 0xa5a5_1234, 0x9e37_79b9_7f4a_7c15];
        let mut reference = vec![Rgb565Pixel::default(); 320 * 240];
        let mut blocks: [Block; 6] = core::array::from_fn(|i| Block {
            x: 12, y: 40 + i as i32 * 25, width: 110, height: 18,
            color: 0, radius: 0, border: 0, align: 0, font: if i % 2 == 0 { 14 } else { 0 },
            wrap: 0, label: c"Progress".as_ptr(),
        });
        for seed in SEEDS {
            let mut random = Random(seed);
            let mut step = 0;
            for mode in 0..8 {
                let mut frame = frame_for(mode, &blocks, &mut random);
                let mut image = if matches!(mode, 0 | 3 | 4) { Some((43, 1)) } else { None };
                let mut saw_partial = false;
                chaos_tick(display, &frame, pixels, &mut reference, image, seed, step);
                for action in 0..48 {
                    step += 1;
                    frame.count = 0;
                    let cycle = action / 12;
                    match action % 12 {
                        0 => {
                            frame.clock = [c"00:00", c"06:30", c"12:34", c"23:59"][cycle].as_ptr();
                            frame.region = phrase(&mut random);
                            frame.indicator = [c"RX", c"GPS", c""][random.next(3) as usize].as_ptr();
                            frame.messages = phrase(&mut random);
                            frame.battery = phrase(&mut random);
                            frame.battery_level = random.next(101) as i32;
                            frame.charging = random.next(2);
                        }
                        1 => { frame.heading = phrase(&mut random); frame.extra = phrase(&mut random); }
                        2 => { frame.buttons[cycle] = [c"Close", c"Prev", c"Send", c"Save"][cycle].as_ptr(); }
                        3 => { frame.notice = if action % 24 == 3 { c"Saved".as_ptr() } else { core::ptr::null() }; }
                        4 => { frame.name = phrase(&mut random); frame.radio = phrase(&mut random); }
                        5 if matches!(mode, 0 | 3 | 4 | 5 | 6) => {
                            let max: usize = if mode == 6 { 2 } else { 6 };
                            rows(&mut frame, [0, max, max / 2, 1][cycle], &mut random);
                        }
                        6 if matches!(mode, 0 | 3 | 4) => { frame.selected = [-1, 0, 5, 2][cycle]; }
                        7 if mode == 5 => {
                            frame.samples = [0, 1, 18, 36][cycle];
                            for sample in &mut frame.signal { *sample = -120 + random.next(81) as i32; }
                        }
                        7 if mode == 6 => { frame.sent_mask = [0, 1, 2, 3][cycle]; }
                        8 if mode == 4 => {
                            let block = &mut blocks[random.next(6) as usize];
                            block.width = 12 + random.next(220) as i32;
                            block.height = 10 + random.next(25) as i32;
                            block.color = [0, 0xffffff, 0xe57500][random.next(3) as usize];
                            block.border = random.next(3) as i32;
                            block.radius = random.next(6) as i32;
                            block.align = random.next(3) as i32;
                            block.font = [0, 12, 14, 20][random.next(4) as usize];
                            block.wrap = random.next(2) as i32;
                            block.label = phrase(&mut random);
                            frame.blocks = blocks.as_ptr();
                            frame.block_count = [0, 1, 3, 6][cycle];
                        }
                        9 if mode == 2 => { frame.grid_x = random.next(32) as i32; frame.grid_y = random.next(32) as i32; }
                        9 if mode == 3 => {
                            frame.grid_x = [0, 1, 2, 3][cycle];
                            frame.row_top = [37, 40, 43, 37][cycle];
                            frame.row_height = [24, 36, 36, 30][cycle];
                            frame.samples = if frame.grid_x == 1 || frame.grid_x == 2 { 5 } else { 0 };
                            frame.signal[..5].copy_from_slice(&[-55, -85, 0, -118, -67]);
                        }
                        10 if matches!(mode, 0 | 3 | 4) => {
                            image = [None, Some((43, 1)), Some((96, 2)), None][cycle];
                            frame.count = 1;
                        }
                        _ => {}
                    }
                    if mode == 1 {
                        for _ in 0..16 {
                            let at = (36 + random.next(181) as usize) * 320 + random.next(320) as usize;
                            pixels[at] = Rgb565Pixel(random.next(65536) as u16);
                        }
                    }
                    let writes = chaos_tick(display, &frame, pixels, &mut reference, image, seed, step);
                    saw_partial |= writes > 0 && writes < if mode == 1 { 59 } else { 240 };
                    if action % 12 == 11 {
                        assert_eq!(writes, 0, "unchanged frame repainted: seed={seed:#x} mode={mode} step={step}");
                    }
                }
                assert!(saw_partial, "no partial repaint exercised: seed={seed:#x} mode={mode}");
            }
            for from in 0..8 {
                for to in 0..8 {
                    let frame = frame_for(from, &blocks, &mut random);
                    let image = if matches!(from, 0 | 3 | 4) { Some((43, 1)) } else { None };
                    step += 1;
                    chaos_tick(display, &frame, pixels, &mut reference, image, seed, step);
                    let frame = frame_for(to, &blocks, &mut random);
                    let image = if matches!(to, 0 | 3 | 4) { Some((43, 1)) } else { None };
                    step += 1;
                    chaos_tick(display, &frame, pixels, &mut reference, image, seed, step);
                }
            }
        }
    }

    // A tile may touch only its counter and row. In particular the RSSI crop
    // must not erase the first pixels of the subtitle, the icon or the next row.
    #[test]
    fn tile_bounds() {
        for (pitch, reading, extra) in [(30, false, false), (36, false, true), (36, true, false), (36, true, true)] {
            let mut pixels = vec![Rgb565Pixel(0); 320 * 240];
            let mut tile = TileLines { target: pixels.as_mut_ptr().cast(), write: record_line,
                                       top: 181, pitch, extra, reading };
            for y in 0..56 {
                tile.process_line(y, 0..320, |line| {
                    for (x, pixel) in line.iter_mut().enumerate() { *pixel = Rgb565Pixel((1+x+y*320) as u16); }
                });
            }
            for (i, pixel) in pixels.iter().enumerate() {
                let (x, y) = (i % 320, i / 320);
                let value = if extra && (16..36).contains(&y) && (188..314).contains(&x) {
                    1 + x + (y-16)*320
                } else if (181..181+pitch).contains(&y) && (!reading || (y < 198 && (184..305).contains(&x))) {
                    1 + x + (y-161)*320
                } else { 0 };
                assert_eq!(pixel.0, value as u16, "tile at {x},{y}");
            }
        }
    }

    // Only the two native M9 pitches can be blitted. Overlapping regular subtitles,
    // a resized viewport, and a pending external icon change require the main scene.
    unsafe fn viewport_bounds(display: &Display) {
        let mut f: Frame = core::mem::zeroed();
        f.mode = 3;
        f.row_top = 37;
        f.row_height = 30;
        f.titles.fill(c"Base".as_ptr());
        update_models(display, &f);
        let empty = Viewport::capture(display, &f, false).unwrap();
        let mut pixels = vec![Rgb565Pixel::default(); 320 * 240];
        let target = pixels.as_mut_ptr().cast();
        let redraw = |chrome| Changes { chrome, rows: 1, ..Changes::default() };
        // A pending footer update must never be swallowed by a simultaneous row change.
        assert!(!empty.repaint(display, &f, redraw(true), target, copy_line));
        assert!(empty.fits(display, &f));
        assert!(Viewport::capture(display, &f, true).is_none());
        f.subtitles[0] = c"Subtitle".as_ptr();
        update_models(display, &f);
        assert!(!empty.fits(display, &f));
        assert!(!empty.repaint(display, &f, redraw(false), target, copy_line));
        let compact = Viewport::capture(display, &f, false).unwrap();
        f.grid_x = 3;
        assert!(compact.fits(display, &f));
        f.grid_x = 0;
        f.subtitles[0] = core::ptr::null();
        update_models(display, &f);
        assert!(!compact.fits(display, &f));
        f.mode = 4;
        assert!(Viewport::capture(display, &f, false).is_none());
        f.mode = 3;
        f.row_height = 36;
        assert!(Viewport::capture(display, &f, false).is_none());
        f.titles[5] = core::ptr::null();
        update_models(display, &f);
        assert!(!compact.fits(display, &f));
        assert!(Viewport::capture(display, &f, false).is_some());
        f.row_top = 36;
        assert!(Viewport::capture(display, &f, false).is_none());
        f.row_top = 37;
        f.block_count = 1;
        assert!(Viewport::capture(display, &f, false).is_none());
        f.block_count = 0;
        f.titles.fill(core::ptr::null());
        update_models(display, &f);
        assert!(Viewport::capture(display, &f, false).is_none());
        f.row_height = 30;
        assert!(Viewport::capture(display, &f, false).is_none());
        f.mode = 5;
        f.samples = 1;
        update_models(display, &f);
        assert_eq!(display.signal.row_data(0), Some(18));
    }

    // Compare each incremental menu operation against the original full Slint scene.
    // In particular a scroll onto the old cursor must clear the 32-pixel icon gutter.
    unsafe fn list_transitions(display: *mut Display, pixels: &mut [Rgb565Pixel]) {
        let mut f: Frame = core::mem::zeroed();
        f.mode = 3;
        f.grid_x = 1;
        f.row_top = 37;
        f.row_height = 36;
        f.samples = 5;
        f.signal[..5].fill(-90);
        f.details[..5].fill(c"-90 dBm".as_ptr());
        f.subtitles[..5].fill(c"3 km / 1 hop / 2m".as_ptr());
        let names = [c"Base", c"Север", c"Alpha", c"Čvor", c"South", c"Forest"];
        let target = pixels.as_mut_ptr().cast();
        let mut reference = vec![Rgb565Pixel::default(); 320 * 240];
        for (step, (start, selected)) in [(0, 0), (1, 4), (0, 3), (0, 4), (1, 4)].into_iter().enumerate() {
            for i in 0..5 { f.titles[i] = names[start+i].as_ptr(); }
            f.selected = selected;
            f.extra = names[step].as_ptr();
            COPIES.store(0, Ordering::Relaxed);
            WRITES.store(0, Ordering::Relaxed);
            assert!(m9_render(display, &f, target, copy_line));
            assert_eq!(COPIES.load(Ordering::Relaxed), [0, 3, 2, 0, 3][step], "scroll {step}");
            if step > 0 {
                // A moved row generates no lines and the counter is sent once per frame.
                let redraws = if step == 2 { 3 } else { 2 };
                assert_eq!(WRITES.load(Ordering::Relaxed), 20 + 36 * redraws);
            }
            check_chaos_frame(display, &f, pixels, &mut reference, None, 1, step);
        }
        // Vary both length and strength, including an expired reading on the highlighted row.
        for value in -128..=0 {
            let i = (-value % 5) as usize;
            f.signal[i] = value;
            let label = std::ffi::CString::new(format!("{value} dBm")).unwrap();
            f.details[i] = if value == 0 { core::ptr::null() } else { label.as_ptr() };
            WRITES.store(0, Ordering::Relaxed);
            assert!(m9_render(display, &f, target, copy_line));
            assert_eq!(WRITES.load(Ordering::Relaxed), if value == -90 { 0 } else { 17 });
            check_chaos_frame(display, &f, pixels, &mut reference, None, 2, -value as usize);
            f.details[i] = c"-90 dBm".as_ptr();
            f.signal[i] = -90;
            assert!(m9_render(display, &f, target, copy_line));
        }
        f.selected = 2;
        f.buttons[0] = c"Back".as_ptr();
        assert!(m9_render(display, &f, target, copy_line));
        check_chaos_frame(display, &f, pixels, &mut reference, None, 3, 0);

        // A duplicate row can be copied without drawing a tile. The new counter must still appear.
        f.titles[0] = f.titles[1];
        f.extra = c"5 / 12".as_ptr();
        assert!(m9_render(display, &f, target, copy_line));
        check_chaos_frame(display, &f, pixels, &mut reference, None, 3, 1);
        // A compact row with a new regular subtitle needs the full scene.
        f.row_height = 30;
        f.grid_x = 0;
        f.subtitles.fill(core::ptr::null());
        assert!(m9_render(display, &f, target, copy_line));
        f.subtitles[4] = c"Last line".as_ptr();
        assert!(m9_render(display, &f, target, copy_line));
        check_chaos_frame(display, &f, pixels, &mut reference, None, 3, 2);
    }

    unsafe fn signal_views(display: *mut Display, pixels: &mut [Rgb565Pixel]) {
        let mut frame: Frame = core::mem::zeroed();
        frame.mode = 3;
        frame.grid_x = 1;
        frame.row_top = 37;
        frame.row_height = 36;
        frame.selected = 0;
        frame.titles[..3].copy_from_slice(&[c"BRDG Long node name".as_ptr(), c"Север".as_ptr(), c"Unknown".as_ptr()]);
        frame.details[..2].copy_from_slice(&[c"-120 dBm".as_ptr(), c"-80 dBm".as_ptr()]);
        frame.subtitles[..3].fill(c"1.5 km / 1 hop / 2m".as_ptr());
        frame.samples = 3;
        frame.signal[..3].copy_from_slice(&[-120, -80, 0]);
        assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
        let ink = Rgb565Pixel(0x0840);
        let orange = Rgb565Pixel(0xfc00);
        assert_eq!(pixels[50 * 320 + 268], orange);
        assert_eq!(pixels[48 * 320 + 275], ink);
        assert_eq!(pixels[82 * 320 + 282], ink);
        assert_eq!(pixels[80 * 320 + 289], orange);
        for bar in 0..5 {
            let x = 268 + 7 * bar;
            let y = 109 + 17 - (4 + 2 * bar);
            assert_eq!(pixels[y * 320 + x], orange);
        }
        let nodes = pixels.to_vec();
        frame.grid_x = 2;
        assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
        assert!(pixels == nodes);
        frame.signal[0] = -50;
        WRITES.store(0, Ordering::Relaxed);
        assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
        assert!(WRITES.load(Ordering::Relaxed) > 0);
        assert_eq!(pixels[42 * 320 + 296], orange);
        frame.signal[0] = 0;
        frame.details[0] = core::ptr::null();
        assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
        assert_eq!(pixels[50 * 320 + 268], ink);

        frame.grid_x = 0;
        assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
        let ordinary = pixels.to_vec();
        frame.signal[0] = -50;
        assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
        assert!(pixels == ordinary);
        frame.grid_x = 3;
        frame.row_height = 30;
        frame.subtitles[0] = c"Find nearby mesh nodes".as_ptr();
        let mut reference = vec![Rgb565Pixel::default(); 320 * 240];
        chaos_tick(display, &frame, pixels, &mut reference, None, 0x52535349, 1);
        frame.subtitles[0] = c"Live received signal strength".as_ptr();
        chaos_tick(display, &frame, pixels, &mut reference, None, 0x52535349, 2);

        frame = core::mem::zeroed();
        frame.mode = 5;
        frame.titles[0] = c"RSSI".as_ptr();
        chaos_tick(display, &frame, pixels, &mut reference, None, 0x52535349, 3);
        let empty = pixels.to_vec();
        let legend = |pixels: &[Rgb565Pixel]| -> Vec<Rgb565Pixel> {
            (120..136).flat_map(|y| pixels[y * 320 + 188..y * 320 + 307].iter().copied()).collect()
        };
        let zero = legend(pixels);
        frame.samples = 1;
        frame.signal[0] = -120;
        chaos_tick(display, &frame, pixels, &mut reference, None, 0x52535349, 4);
        let one = legend(pixels);
        assert_ne!(zero, one);
        frame.samples = 36;
        for (i, sample) in frame.signal.iter_mut().enumerate() { *sample = -120 + (i % 16) as i32 * 5; }
        chaos_tick(display, &frame, pixels, &mut reference, None, 0x52535349, 5);
        assert!(pixels != empty);
        assert_ne!(one, legend(pixels));
        for (i, (rssi, y)) in [(-120, 188), (-80, 164), (-40, 143)].into_iter().enumerate() {
            frame.signal[35] = rssi;
            chaos_tick(display, &frame, pixels, &mut reference, None, 0x52535349, 6 + i);
            assert_eq!(pixels[y * 320 + 300], orange);
            assert_eq!(pixels[(y - 1) * 320 + 300], ink);
        }
    }

    // A row change must invalidate the LCD once. Reusing the same row must not resubmit it.
    // Force a new target for every pass. Only the two map modes may bypass the
    // red writer, and a blank area must still be written on a full refresh.
    unsafe fn check_full_lines(display: *mut Display) {
        unsafe extern "C" fn write_red(target: *mut core::ffi::c_void, y: u32, line: *const u8) {
            assert!(y < 240);
            assert_eq!(line as usize % 4, 0);
            let dst = target.cast::<Rgb565Pixel>().add(y as usize * 320);
            for (x, &red) in core::slice::from_raw_parts(line, 320).iter().enumerate() {
                assert!(red < 32);
                *dst.add(x) = Rgb565Pixel(red as u16);
            }
        }

        let mut random = Random(0x203050);
        let blocks = core::mem::zeroed();
        let mut reference = vec![Rgb565Pixel(0xfefe); 320 * 240];
        let mut result = reference.clone();
        for mode in 0..8 {
            let frame = frame_for(mode, &blocks, &mut random);
            result.fill(Rgb565Pixel(0xfefe));
            reference.fill(Rgb565Pixel(0xfefe));
            (*display).red_line = None;
            assert!(m9_render(display, &frame, reference.as_mut_ptr().cast(), copy_line));
            (*display).red_line = Some(write_red);
            assert!(m9_render(display, &frame, result.as_mut_ptr().cast(), copy_line));
            for (i, (actual, source)) in result.iter().zip(&reference).enumerate() {
                let expected = if matches!(mode, 1 | 2) { source.0 } else { source.0 >> 11 };
                assert_eq!(actual.0, expected, "screen {mode}, pixel {i}");
            }
        }
        (*display).red_line = None;
    }

    unsafe fn check_panel_transitions(display: &Display) {
        assert_eq!(display.writer, 0);
        let mut frame: Frame = core::mem::zeroed();
        frame.mode = 3;
        frame.grid_x = 1;
        frame.titles[0] = c"BASE".as_ptr();
        frame.titles[1] = c"BRDG".as_ptr();
        frame.sent_mask = 2;
        frame.signal[0] = -90;
        frame.signal[1] = -85;
        frame.samples = 1;
        let mut block: Block = core::mem::zeroed();
        block.wrap = 1;
        frame.block_count = 1;
        frame.blocks = &block;
        assert!(update_models(display, &frame).any());
        assert!(!update_models(display, &frame).any());
        let base = display.items.row_data(0).unwrap();
        let bridge = display.items.row_data(1).unwrap();
        assert!(!base.sent && bridge.sent);
        assert_eq!((base.strength, bridge.strength), (9, 0));
        assert!(display.blocks.row_data(0).unwrap().multiline);
        block.wrap = 0;
        frame.blocks = &block;
        assert!(update_models(display, &frame).any());
        assert!(!display.blocks.row_data(0).unwrap().multiline);
        frame.grid_x = 0;
        assert!(update_models(display, &frame).any());
        assert_eq!(display.items.row_data(0).unwrap().strength, 0);
        frame.titles[1] = core::ptr::null();
        assert!(update_models(display, &frame).any());
        assert_eq!(display.items.row_count(), 1);
        assert!(!update_models(display, &frame).any());
        frame.language = 1;
        assert!(update_properties(&display.ui, &frame));
        assert!(display.ui.get_international());
        assert!(!update_properties(&display.ui, &frame));
        frame.battery = c"USB".as_ptr();
        assert!(update_properties(&display.ui, &frame));
        frame.battery_level = 25;
        assert!(update_properties(&display.ui, &frame));
        assert!(!display.ui.get_charging());
        frame.charging = 1;
        assert!(update_properties(&display.ui, &frame));
        assert!(display.ui.get_charging());
        assert!(!update_properties(&display.ui, &frame));
    }

    #[test]
    fn repaint_pages_without_display_server() {
        // A reused home frame used to mask transitions that forgot to request a repaint.
        unsafe extern "C" fn copy_row(target: *mut core::ffi::c_void, from: u32, to: u32, pitch: u32) {
            COPIES.fetch_add(1, Ordering::Relaxed);
            let buffer = core::slice::from_raw_parts_mut(target.cast::<Rgb565Pixel>(), 320 * 240);
            for y in 0..pitch as usize {
                let src = (from as usize + y) * 320;
                buffer.copy_within(src + 32..src + 320, (to as usize + y) * 320 + 32);
            }
        }
        let display = m9_create(copy_row, None);
        assert!(!display.is_null());
        unsafe { check_panel_transitions(&*display); }
        let mut frame: Frame = unsafe { core::mem::zeroed() };
        let mut pixels = vec![Rgb565Pixel::default(); 320 * 240];
        unsafe {
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert!(!(*display).ui.get_international());
            for bars in [1, 3, 5, 6, 0] {
                frame.bars = bars;
                assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
                assert_eq!((*display).ui.get_bars(), bars.min(5) as i32);
                for i in 0..5 {
                    let lit = pixels[10 * 320 + 4 + 2 * i] == Rgb565Pixel(0xfc00);
                    assert_eq!(lit, i < bars as usize);
                }
            }
            frame.language = 21;
            frame.history_caption = c"Історія".as_ptr();
            frame.empty_caption = c"Немає даних".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert!((*display).ui.get_international());
            assert_eq!((*display).ui.get_history_caption().as_str(), "Історія");
            assert_eq!((*display).ui.get_empty_caption().as_str(), "Немає даних");
            frame.language = 0;
            frame.history_caption = core::ptr::null();
            frame.empty_caption = core::ptr::null();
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
            assert_ne!(pixels[180 * 320 + 300], pixels[180 * 320 + 304]);
            frame.mode = 6;
            frame.sent_mask = 1;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_ne!(pixels[120 * 320 + 305], pixels[120 * 320 + 20]);
            frame.mode = 7;
            frame.name = c"Встречаемся у моста".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_eq!(pixels[120 * 320 + 305], pixels[120 * 320 + 20]);

            frame = core::mem::zeroed();
            frame.mode = 1;
            frame.heading = c"> Map".as_ptr();
            pixels[36 * 320..217 * 320].fill(Rgb565Pixel(0x1234));
            WRITES.store(0, Ordering::Relaxed);
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert!(WRITES.load(Ordering::Relaxed) > 0);
            assert!(pixels[36 * 320..217 * 320].iter().all(|p| *p == Rgb565Pixel(0x1234)));
            let chart = pixels.clone();
            WRITES.store(0, Ordering::Relaxed);
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_eq!(WRITES.load(Ordering::Relaxed), 0);
            assert_eq!(pixels, chart);
            frame.extra = c"Follow".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert!(WRITES.load(Ordering::Relaxed) > 0);
            assert!(pixels[36 * 320..217 * 320].iter().all(|p| *p == Rgb565Pixel(0x1234)));
            let mut other = vec![Rgb565Pixel(0x1234); 320 * 240];
            WRITES.store(0, Ordering::Relaxed);
            assert!(m9_render(display, &frame, other.as_mut_ptr().cast(), copy_line));
            assert!(WRITES.load(Ordering::Relaxed) > 0);
            assert_eq!(pixels, other);

            frame = core::mem::zeroed();
            frame.mode = 0;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            WRITES.store(0, Ordering::Relaxed);
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_eq!(WRITES.load(Ordering::Relaxed), 0);
            frame.count = 1;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert!(WRITES.load(Ordering::Relaxed) > 0);

            frame = core::mem::zeroed();
            frame.mode = 4;
            let mut block = Block { x: 10, y: 80, width: 20, height: 10, color: 0,
                                    radius: 0, border: 0, align: 0, font: 0, wrap: 0, label: core::ptr::null() };
            frame.blocks = &block;
            frame.block_count = 1;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            let before = pixels[85 * 320 + 80];
            WRITES.store(0, Ordering::Relaxed);
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_eq!(WRITES.load(Ordering::Relaxed), 0);
            block.width = 100;
            frame.blocks = &block;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_ne!(pixels[85 * 320 + 80], before);
            let progress = pixels.clone();
            frame.notice = c"Saved".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_ne!(pixels, progress);
            frame.notice = core::ptr::null();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_eq!(pixels, progress);
            frame.block_count = 0;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_eq!(pixels[85 * 320 + 80], before);

            frame.block_count = 1;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            block.width = 70;
            frame.blocks = &block;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            block.width = 90;
            frame.blocks = &block;
            WRITES.store(0, Ordering::Relaxed);
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert!(WRITES.load(Ordering::Relaxed) < 240);
            let mut reference = vec![Rgb565Pixel::default(); 320 * 240];
            assert!(m9_render(display, &frame, reference.as_mut_ptr().cast(), copy_line));
            assert_eq!(pixels, reference);

            frame = core::mem::zeroed();
            frame.mode = 3;
            frame.row_top = 37;
            frame.row_height = 36;
            frame.titles[0] = c"Nodes".as_ptr();
            frame.titles[1] = c"Other".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            frame.titles[0] = c"Devices".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            frame.titles[1] = core::ptr::null();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert!(m9_render(display, &frame, reference.as_mut_ptr().cast(), copy_line));
            assert_eq!(pixels, reference);

            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            frame.extra = c"One".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            let icon_pixel = 45 * 320 + 16;
            let base = pixels[icon_pixel];
            pixels[icon_pixel] = Rgb565Pixel(base.0 ^ 0xffff);
            frame.extra = c"Two".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_ne!(pixels[icon_pixel], base);
            frame.count = 1;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_eq!(pixels[icon_pixel], base);

            frame.count = 0;
            frame.clock = c"12:00".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            icon(&mut pixels, 8, 1);
            frame.clock = c"12:01".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            icon(&mut pixels, 8, 1);
            compare_full(display, &mut frame, &mut pixels, Some((8, 1)));

            frame.row_top = 210;
            frame.row_height = 24;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            icon(&mut pixels, 218, 1);
            frame.notice = c"Saved".as_ptr();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            icon(&mut pixels, 218, 1);
            compare_full(display, &mut frame, &mut pixels, Some((218, 1)));
            frame.notice = core::ptr::null();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            icon(&mut pixels, 218, 1);
            compare_full(display, &mut frame, &mut pixels, Some((218, 1)));

            frame.count = 1;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            icon(&mut pixels, 218, 2);
            compare_full(display, &mut frame, &mut pixels, Some((218, 2)));
            frame.count = 1;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            compare_full(display, &mut frame, &mut pixels, None);

            frame = core::mem::zeroed();
            assert!(!m9_render(core::ptr::null_mut(), &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert!(!m9_render(display, core::ptr::null(), pixels.as_mut_ptr().cast(), copy_line));
            assert!(!m9_render(display, &frame, core::ptr::null_mut(), copy_line));
            frame.mode = 4;
            frame.block_count = 1;
            let before_invalid = pixels.clone();
            assert!(!m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_eq!(pixels, before_invalid);
            frame.block_count = 0;
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            frame.mode = 7;
            frame.name = b"\xff\0".as_ptr().cast();
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            frame.name = c"?".as_ptr();
            WRITES.store(0, Ordering::Relaxed);
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_eq!(WRITES.load(Ordering::Relaxed), 0);
            frame.mode = 5;
            frame.samples = u32::MAX;
            frame.signal.fill(-90);
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            frame.samples = 36;
            WRITES.store(0, Ordering::Relaxed);
            assert!(m9_render(display, &frame, pixels.as_mut_ptr().cast(), copy_line));
            assert_eq!(WRITES.load(Ordering::Relaxed), 0);

            viewport_bounds(&*display);
            list_transitions(display, &mut pixels);
            signal_views(display, &mut pixels);
            randomized_screens(display, &mut pixels);
            check_full_lines(display);
            let window = Rc::downgrade(&(*display).window);
            let rows = Rc::downgrade(&(*display).row_window);
            m9_destroy(display);
            assert!(window.upgrade().is_none() && rows.upgrade().is_none());
        }
    }
}
