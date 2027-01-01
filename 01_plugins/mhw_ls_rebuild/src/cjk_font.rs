//! 中文字体：在 forge_onImGuiInit 时机（字体图集锁定前）从 romfs 加载。
//! 渲染时通过 push()/pop() 切换；加载失败时回退 ImGui 默认字体（仅 ASCII）。
//! forge 的 romfs 挂载点是 "app"，默认字体位于 app:/nativeNX/forge/fonts/。
use core::ffi::CStr;
use core::sync::atomic::{AtomicU32, Ordering};

use forge::imgui::font::ImFont;
use forge::sys::imgui::ImFontConfig;

static FONT_PTR: AtomicU32 = AtomicU32::new(0);

#[inline(always)]
unsafe fn font_from_raw(p: u32) -> ImFont {
    unsafe { core::mem::transmute::<u32, ImFont>(p) }
}

/// 在 forge_onImGuiInit 里调用一次。此时字体图集尚未锁定，可安全 AddFontFromFileTTF。
pub fn init() {
    const PATHS: &[&[u8]] = &[
        b"app:/nativeNX/forge/fonts/cjk.ttf\0",
        b"romfs:/font/cjk.ttf\0",
    ];
    const GLYPHS: [u16; 5] = [0x0020, 0x00FF, 0x4E00, 0x9FFF, 0x0000];
    for cand in PATHS {
        let Ok(path) = CStr::from_bytes_with_nul(cand) else { continue };
        let mut cfg: ImFontConfig = unsafe { core::mem::zeroed() };
        cfg.SizePixels = 18.0;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        if let Some(font) = ImFont::load_with(path, 18.0, &cfg, Some(&GLYPHS)) {
            FONT_PTR.store(font.raw() as u32, Ordering::Relaxed);
            return;
        }
    }
}

pub fn get() -> Option<ImFont> {
    let p = FONT_PTR.load(Ordering::Relaxed);
    if p == 0 { None } else { Some(unsafe { font_from_raw(p) }) }
}

pub fn push() -> bool {
    match get() {
        Some(f) => { forge::imgui::font::push_font(&f, None); true }
        None => false,
    }
}

pub fn pop() {
    forge::imgui::font::pop_font();
}
