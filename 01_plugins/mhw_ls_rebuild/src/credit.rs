//! 世界风格太刀 右上角署名。
//! 使用中文字体直接绘制文本，替换原像素位图（RUNS）。
use core::sync::atomic::{AtomicBool, Ordering};
use forge::imgui::{color::color, context, draw::DrawList};
use forge::sys::imgui::ImVec2;

use crate::cjk_font;

static VISIBLE: AtomicBool = AtomicBool::new(false);

#[unsafe(no_mangle)]
extern "C" fn ml_world_credit() {
    VISIBLE.store(true, Ordering::Relaxed);
}

pub fn draw() {
    if !VISIBLE.swap(false, Ordering::Relaxed) { return; }
    let size = context::get_io().DisplaySize;
    let s = (size.x / 1280.).min(size.y / 720.);
    if s <= 0. { return; }
    let right = size.x - 18. * s;
    let left = right - 224. * s;
    let top = (size.y - 720. * s) * 0.5 + 5. * s;
    let p = |x: f32, y: f32| ImVec2::new(left + x*s, top + y*s);
    let dl = DrawList::foreground();
    dl.add_rect_filled(p(0., 0.), p(224., 36.), color(29, 18, 14, 228), 2. * s);
    dl.add_rect_filled(p(0., 2.), p(3., 34.), color(233, 186, 78, 255), 0.);

    /* 用中文字体直接绘制署名，替换原像素位图。加载失败则不绘制文字。 */
    if let Some(font) = cjk_font::get() {
        dl.add_text_with_font(&font, 16. * s, p(10., 10.), color(255, 247, 219, 255), "幼刀CDD&阿彦少爷");
    }
}
