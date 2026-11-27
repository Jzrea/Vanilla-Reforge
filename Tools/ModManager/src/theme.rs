//! Generals Reforged launcher chrome: accent sampling from splash art and custom widgets.

use egui::{
    self, Color32, CornerRadius, FontId, Frame, Response, Sense, Stroke, StrokeKind,
    Ui, Visuals, Widget,
};
use image::DynamicImage;

pub const BUTTON_HEIGHT: f32 = 38.0;
pub const SECONDARY_MIN_WIDTH: f32 = 150.0;
pub const LAUNCH_MIN_WIDTH: f32 = 190.0;
pub const BUTTON_ROW_GAP: f32 = 14.0;
pub const HOME_SIDE_WIDTH: f32 = 160.0;
pub const HOME_LAUNCH_WIDTH: f32 = 240.0;
pub const HOME_LAUNCH_HEIGHT: f32 = 52.0;
pub const HOME_ROW2_WIDTH: f32 = 155.0;
/// Install_Final.bmp is 800×600 → lock window to 4:3.
pub const VIEWPORT_ASPECT: f32 = 800.0 / 600.0;
pub const MIN_INNER_WIDTH: f32 = 640.0;
pub const MIN_INNER_HEIGHT: f32 = 480.0;
/// Reference design size (Install_Final.bmp).
pub const DESIGN_WIDTH: f32 = 800.0;
pub const DESIGN_HEIGHT: f32 = 600.0;
/// Green-line lock: bottom edge of the secondary button row (user annotation).
pub const ROW2_BOTTOM_FRAC: f32 = 0.9156;
pub const HOME_ROW_STACK_GAP: f32 = 18.0;

/// Cool blue accent when no splash is loaded (Generals / Install_Final tone).
const FALLBACK_ACCENT: Color32 = Color32::from_rgb(72, 148, 210);
const FALLBACK_GLOW: Color32 = Color32::from_rgb(118, 188, 238);
const FALLBACK_DARK: Color32 = Color32::from_rgb(10, 12, 16);
const BUTTON_FILL: Color32 = Color32::from_rgb(8, 8, 10);
const BUTTON_FILL_EMPHASIS: Color32 = Color32::from_rgb(14, 14, 18);

#[derive(Clone, Debug)]
pub struct LauncherTheme {
    pub accent: Color32,
    pub glow: Color32,
    pub panel_fill: Color32,
    pub button_fill: Color32,
}

impl Default for LauncherTheme {
    fn default() -> Self {
        fallback_theme()
    }
}

pub fn fallback_theme() -> LauncherTheme {
    LauncherTheme {
        accent: FALLBACK_ACCENT,
        glow: FALLBACK_GLOW,
        panel_fill: FALLBACK_DARK,
        button_fill: BUTTON_FILL,
    }
}

/// Sample dominant cool midtone and a brighter glow from splash bitmap pixels.
pub fn sample_from_image(image: &DynamicImage) -> LauncherTheme {
    let thumb = image.thumbnail(96, 96);
    let rgba = thumb.to_rgba8();

    let mut cool_mid: Vec<(u32, u32, u32, u32)> = Vec::new();
    let mut cool_bright: Vec<(u32, u32, u32, u32)> = Vec::new();

    for pixel in rgba.pixels() {
        let [r, g, b, a] = pixel.0;
        if a < 96 {
            continue;
        }
        let lum = 0.299 * f32::from(r) + 0.587 * f32::from(g) + 0.114 * f32::from(b);
        if !(50.0..=220.0).contains(&lum) {
            continue;
        }
        let cool = f32::from(b) >= f32::from(r) * 0.88 && b >= g.saturating_sub(14);
        if !cool {
            continue;
        }
        cool_mid.push((u32::from(r), u32::from(g), u32::from(b), u32::from(a)));
        if lum >= 100.0 {
            cool_bright.push((u32::from(r), u32::from(g), u32::from(b), u32::from(a)));
        }
    }

    let accent = average_rgb(&cool_mid).unwrap_or([72, 148, 210]);
    let glow_src = average_rgb(&cool_bright).unwrap_or([
        accent[0].saturating_add(40).min(255),
        accent[1].saturating_add(32).min(255),
        accent[2].saturating_add(28).min(255),
    ]);

    LauncherTheme {
        accent: Color32::from_rgb(accent[0], accent[1], accent[2]),
        glow: Color32::from_rgb(glow_src[0], glow_src[1], glow_src[2]),
        panel_fill: FALLBACK_DARK,
        button_fill: BUTTON_FILL,
    }
}

fn average_rgb(pixels: &[(u32, u32, u32, u32)]) -> Option<[u8; 3]> {
    if pixels.is_empty() {
        return None;
    }
    let (mut r, mut g, mut b, mut w) = (0u64, 0u64, 0u64, 0u64);
    for &(pr, pg, pb, pa) in pixels {
        let weight = u64::from(pa.max(1));
        r += u64::from(pr) * weight;
        g += u64::from(pg) * weight;
        b += u64::from(pb) * weight;
        w += weight;
    }
    if w == 0 {
        return None;
    }
    Some([
        (r / w).min(255) as u8,
        (g / w).min(255) as u8,
        (b / w).min(255) as u8,
    ])
}

pub fn apply_visuals(ctx: &egui::Context, theme: &LauncherTheme) {
    let mut visuals = Visuals::dark();
    visuals.panel_fill = theme.panel_fill;
    visuals.window_fill = theme.panel_fill;
    visuals.extreme_bg_color = Color32::from_rgb(4, 5, 7);
    visuals.faint_bg_color = Color32::from_rgb(18, 20, 24);
    visuals.widgets.noninteractive.bg_fill = theme.panel_fill;
    visuals.widgets.inactive.bg_fill = theme.button_fill;
    visuals.widgets.inactive.fg_stroke.color = Color32::WHITE;
    visuals.widgets.inactive.bg_stroke = Stroke::new(1.0_f32, theme.accent);
    visuals.widgets.hovered.bg_fill = BUTTON_FILL_EMPHASIS;
    visuals.widgets.hovered.fg_stroke.color = Color32::WHITE;
    visuals.widgets.hovered.bg_stroke = Stroke::new(1.0_f32, theme.glow);
    visuals.widgets.active.bg_fill = BUTTON_FILL_EMPHASIS;
    visuals.widgets.active.fg_stroke.color = Color32::WHITE;
    visuals.widgets.active.bg_stroke = Stroke::new(1.25_f32, theme.glow);
    visuals.widgets.open.bg_fill = theme.button_fill;
    visuals.selection.bg_fill = theme.accent.gamma_multiply(0.35);
    visuals.selection.stroke.color = theme.glow;
    visuals.hyperlink_color = theme.glow;
    visuals.warn_fg_color = theme.glow;
    visuals.override_text_color = Some(Color32::WHITE);
    visuals.window_corner_radius = CornerRadius::ZERO;
    visuals.menu_corner_radius = CornerRadius::ZERO;
    visuals.collapsing_header_frame = true;
    ctx.set_visuals(visuals);
}

pub fn content_panel_frame(theme: &LauncherTheme) -> Frame {
    Frame::new()
        .fill(theme.panel_fill)
        .stroke(Stroke::new(1.0_f32, theme.accent))
        .corner_radius(CornerRadius::ZERO)
        .inner_margin(egui::Margin::symmetric(12, 12))
}

fn paint_accent_chrome(
    painter: &egui::Painter,
    rect: egui::Rect,
    hovered: bool,
    emphasis: bool,
    fill: Color32,
    theme: &LauncherTheme,
) {
    painter.rect_filled(rect, 0.0, fill);

    let accent = if hovered {
        theme.glow
    } else {
        theme.accent
    };
    let glow = theme.glow.gamma_multiply(if hovered { 1.0 } else { 0.78 });

    let glow_stroke = Stroke::new(if emphasis { 2.5_f32 } else { 2.0_f32 }, glow);
    let accent_stroke = Stroke::new(2.0_f32, accent);

    let outer = rect.expand(0.75);
    painter.rect_stroke(outer, 0.0, glow_stroke, StrokeKind::Outside);
    painter.rect_stroke(rect, 0.0, accent_stroke, StrokeKind::Inside);
}

pub fn accent_button_width(ui: &Ui, label: &str, emphasis: bool) -> f32 {
    let min_width = if emphasis {
        LAUNCH_MIN_WIDTH
    } else {
        SECONDARY_MIN_WIDTH
    };
    accent_button_size(ui, label, min_width, emphasis).x
}

pub fn checked_label(label: &str, checked: bool) -> String {
    if checked {
        format!("[x] {label}")
    } else {
        label.to_string()
    }
}

pub fn accent_toggle_width(ui: &Ui, label: &str, checked: bool) -> f32 {
    accent_button_size(ui, &checked_label(label, checked), SECONDARY_MIN_WIDTH, false).x
}

/// Scaled Home control layout. Anchors secondary-row **bottoms** to [`ROW2_BOTTOM_FRAC`],
/// then stacks Launch / sides above with the same relative gaps. All sizes scale with window.
#[derive(Clone, Copy, Debug)]
pub struct HomeLayout {
    pub scale: f32,
    pub gap: f32,
    pub side_w: f32,
    pub side_h: f32,
    pub launch_w: f32,
    pub launch_h: f32,
    pub row2_w: f32,
    pub row2_h: f32,
    pub launch: egui::Rect,
    pub side_left: egui::Rect,
    pub side_right: egui::Rect,
    pub row2: [egui::Rect; 4],
}

pub fn home_layout(full: egui::Rect) -> HomeLayout {
    let scale = (full.width() / DESIGN_WIDTH)
        .min(full.height() / DESIGN_HEIGHT)
        .clamp(0.75, 2.5);
    let gap = BUTTON_ROW_GAP * scale;
    let stack_gap = HOME_ROW_STACK_GAP * scale;
    let side_w = HOME_SIDE_WIDTH * scale;
    let side_h = BUTTON_HEIGHT * scale;
    let launch_w = HOME_LAUNCH_WIDTH * scale;
    let launch_h = HOME_LAUNCH_HEIGHT * scale;
    let row2_w = HOME_ROW2_WIDTH * scale;
    let row2_h = BUTTON_HEIGHT * scale;

    let center_x = full.center().x;
    let row2_bottom = full.top() + full.height() * ROW2_BOTTOM_FRAC;
    let row2_top = row2_bottom - row2_h;

    let launch_bottom = row2_top - stack_gap;
    let launch_top = launch_bottom - launch_h;
    let side_top = launch_top + (launch_h - side_h) * 0.5;

    let launch = egui::Rect::from_min_size(
        egui::pos2(center_x - launch_w * 0.5, launch_top),
        egui::vec2(launch_w, launch_h),
    );
    let side_left = egui::Rect::from_min_size(
        egui::pos2(launch.left() - gap - side_w, side_top),
        egui::vec2(side_w, side_h),
    );
    let side_right = egui::Rect::from_min_size(
        egui::pos2(launch.right() + gap, side_top),
        egui::vec2(side_w, side_h),
    );

    let row2_count = 4.0_f32;
    let row2_total = row2_count * row2_w + (row2_count - 1.0) * gap;
    let row2_origin_x = center_x - row2_total * 0.5;
    let row2 = std::array::from_fn(|i| {
        let x = row2_origin_x + i as f32 * (row2_w + gap);
        egui::Rect::from_min_size(egui::pos2(x, row2_top), egui::vec2(row2_w, row2_h))
    });

    HomeLayout {
        scale,
        gap,
        side_w,
        side_h,
        launch_w,
        launch_h,
        row2_w,
        row2_h,
        launch,
        side_left,
        side_right,
        row2,
    }
}

pub fn home_slot_ui<R>(ui: &mut Ui, rect: egui::Rect, add: impl FnOnce(&mut Ui) -> R) -> R {
    ui.scope_builder(egui::UiBuilder::new().max_rect(rect), |ui| {
        ui.set_width(rect.width());
        ui.set_height(rect.height());
        add(ui)
    })
    .inner
}

fn accent_button_size(ui: &Ui, label: &str, min_width: f32, emphasis: bool) -> egui::Vec2 {
    let font = if emphasis {
        FontId::proportional(17.0)
    } else {
        FontId::proportional(16.0)
    };
    let galley = ui
        .painter()
        .layout_no_wrap(label.to_owned(), font, Color32::WHITE);
    let text_w = galley.size().x;
    egui::vec2(
        (text_w + 36.0).max(min_width),
        BUTTON_HEIGHT,
    )
}

pub fn accent_button_response(
    ui: &mut Ui,
    label: &str,
    emphasis: bool,
    min_width: f32,
    theme: &LauncherTheme,
    exact_width: bool,
    height: f32,
) -> Response {
    let size = if exact_width {
        egui::vec2(min_width, height)
    } else {
        let floor = if emphasis {
            LAUNCH_MIN_WIDTH
        } else {
            SECONDARY_MIN_WIDTH
        };
        // Callers that pass min_width below the floor opt into compact buttons.
        let min_w = if min_width < floor {
            min_width
        } else {
            min_width.max(floor)
        };
        let mut s = accent_button_size(ui, label, min_w, emphasis);
        s.y = height;
        s
    };
    let (rect, response) = ui.allocate_exact_size(size, Sense::click());
    let hovered = response.hovered();
    let fill = if emphasis || hovered {
        BUTTON_FILL_EMPHASIS
    } else {
        BUTTON_FILL
    };
    paint_accent_chrome(ui.painter(), rect, hovered, emphasis, fill, theme);

    let font = if emphasis {
        FontId::proportional(17.0)
    } else {
        FontId::proportional(16.0)
    };
    ui.painter().text(
        rect.center(),
        egui::Align2::CENTER_CENTER,
        label,
        font,
        Color32::WHITE,
    );

    response
}

pub struct AccentButton<'a> {
    label: &'a str,
    theme: &'a LauncherTheme,
    emphasis: bool,
    min_width: f32,
    exact_width: bool,
    height: f32,
}

impl Widget for AccentButton<'_> {
    fn ui(self, ui: &mut Ui) -> Response {
        accent_button_response(
            ui,
            self.label,
            self.emphasis,
            self.min_width,
            self.theme,
            self.exact_width,
            self.height,
        )
    }
}

/// Settings footer control: fixed `SECONDARY_MIN_WIDTH` × `BUTTON_HEIGHT` (Save may use emphasis stroke).
pub fn settings_footer_button<'a>(
    label: &'a str,
    theme: &'a LauncherTheme,
    emphasis: bool,
) -> AccentButton<'a> {
    AccentButton {
        label,
        theme,
        emphasis,
        min_width: SECONDARY_MIN_WIDTH,
        exact_width: true,
        height: BUTTON_HEIGHT,
    }
}

pub fn accent_button<'a>(
    label: &'a str,
    theme: &'a LauncherTheme,
    emphasis: bool,
) -> AccentButton<'a> {
    let min_width = if emphasis { LAUNCH_MIN_WIDTH } else { SECONDARY_MIN_WIDTH };
    AccentButton {
        label,
        theme,
        emphasis,
        min_width,
        exact_width: false,
        height: BUTTON_HEIGHT,
    }
}

pub fn accent_home_fixed_button<'a>(
    label: &'a str,
    theme: &'a LauncherTheme,
    emphasis: bool,
    width: f32,
    height: f32,
) -> AccentButton<'a> {
    AccentButton {
        label,
        theme,
        emphasis,
        min_width: width,
        exact_width: true,
        height,
    }
}

pub struct AccentToggle<'a> {
    checked: &'a mut bool,
    label: &'a str,
    theme: &'a LauncherTheme,
    slot_width: Option<f32>,
    height: f32,
}

impl Widget for AccentToggle<'_> {
    fn ui(self, ui: &mut Ui) -> Response {
        let display = checked_label(self.label, *self.checked);
        let (min_w, exact) = match self.slot_width {
            Some(w) => (w, true),
            None => (SECONDARY_MIN_WIDTH, false),
        };
        let mut response = accent_button_response(
            ui,
            &display,
            false,
            min_w,
            self.theme,
            exact,
            self.height,
        );
        if response.clicked() {
            *self.checked = !*self.checked;
            response.mark_changed();
        }
        response
    }
}

pub fn accent_checkbox<'a>(
    checked: &'a mut bool,
    label: &'a str,
    theme: &'a LauncherTheme,
) -> AccentToggle<'a> {
    AccentToggle {
        checked,
        label,
        theme,
        slot_width: None,
        height: BUTTON_HEIGHT,
    }
}

pub fn accent_home_side_checkbox<'a>(
    checked: &'a mut bool,
    label: &'a str,
    theme: &'a LauncherTheme,
) -> AccentToggle<'a> {
    AccentToggle {
        checked,
        label,
        theme,
        slot_width: Some(HOME_SIDE_WIDTH),
        height: BUTTON_HEIGHT,
    }
}

/// Soft edge darkening so overlay controls stay readable on bright splash art.
pub fn paint_vignette(painter: &egui::Painter, rect: egui::Rect) {
    let h = rect.height();
    let w = rect.width();
    let bands = 10usize;
    for i in 0..bands {
        let t0 = i as f32 / bands as f32;
        let t1 = (i + 1) as f32 / bands as f32;
        let y0 = rect.bottom() - h * t0;
        let y1 = rect.bottom() - h * t1;
        let alpha = (30.0 + 140.0 * t0 * t0) as u8;
        painter.rect_filled(
            egui::Rect::from_min_max(egui::pos2(rect.left(), y1), egui::pos2(rect.right(), y0)),
            0.0,
            Color32::from_black_alpha(alpha),
        );
    }
    let side = 72.0_f32.min(w * 0.2);
    for (left, right) in [
        (rect.left(), rect.left() + side),
        (rect.right() - side, rect.right()),
    ] {
        painter.rect_filled(
            egui::Rect::from_min_max(
                egui::pos2(left, rect.top()),
                egui::pos2(right, rect.bottom()),
            ),
            0.0,
            Color32::from_black_alpha(72),
        );
    }
    painter.rect_filled(
        egui::Rect::from_min_max(
            egui::pos2(rect.left(), rect.top()),
            egui::pos2(rect.right(), rect.top() + 48.0),
        ),
        0.0,
        Color32::from_black_alpha(56),
    );
}

pub fn paint_hero_cover(painter: &egui::Painter, tex: &egui::TextureHandle, rect: egui::Rect) {
    paint_hero_cover_tinted(painter, tex, rect, Color32::WHITE);
}

pub fn paint_hero_cover_tinted(
    painter: &egui::Painter,
    tex: &egui::TextureHandle,
    rect: egui::Rect,
    tint: Color32,
) {
    let tex_size = tex.size_vec2();
    if tex_size.x <= 0.0 || tex_size.y <= 0.0 {
        return;
    }
    let screen_aspect = rect.width() / rect.height();
    let tex_aspect = tex_size.x / tex_size.y;
    let uv = if tex_aspect > screen_aspect {
        let visible = screen_aspect / tex_aspect;
        let pad = (1.0 - visible) * 0.5;
        egui::Rect::from_min_max(egui::pos2(pad, 0.0), egui::pos2(1.0 - pad, 1.0))
    } else {
        let visible = tex_aspect / screen_aspect;
        let pad = (1.0 - visible) * 0.5;
        egui::Rect::from_min_max(egui::pos2(0.0, pad), egui::pos2(1.0, 1.0 - pad))
    };
    painter.image(tex.id(), rect, uv, tint);
}

/// Dark panel with a faint splash wash (secondary pages — readable, not Home poster).
pub fn paint_page_background(
    painter: &egui::Painter,
    rect: egui::Rect,
    theme: &LauncherTheme,
    wash: Option<&egui::TextureHandle>,
) {
    painter.rect_filled(rect, 0.0, theme.panel_fill);
    if let Some(tex) = wash {
        paint_hero_cover_tinted(painter, tex, rect, Color32::from_white_alpha(48));
        painter.rect_filled(rect, 0.0, Color32::from_black_alpha(170));
    }
    paint_vignette(painter, rect);
}

/// Semi-opaque content frame over page wash.
pub fn content_overlay_frame(theme: &LauncherTheme) -> Frame {
    Frame::new()
        .fill(Color32::from_rgba_unmultiplied(8, 10, 14, 220))
        .stroke(Stroke::new(1.0_f32, theme.accent))
        .corner_radius(CornerRadius::ZERO)
        .inner_margin(egui::Margin::symmetric(12, 12))
}

pub fn accent_group_frame(theme: &LauncherTheme) -> Frame {
    Frame::new()
        .fill(Color32::from_rgb(12, 14, 18))
        .stroke(Stroke::new(1.0_f32, theme.accent))
        .corner_radius(CornerRadius::ZERO)
        .inner_margin(egui::Margin::same(8))
}

pub fn mod_card_frame(theme: &LauncherTheme, selected: bool) -> Frame {
    let stroke = if selected {
        Stroke::new(2.0_f32, theme.glow)
    } else {
        Stroke::new(1.0_f32, theme.accent)
    };
    Frame::new()
        .fill(Color32::from_rgb(8, 10, 14))
        .stroke(stroke)
        .corner_radius(CornerRadius::ZERO)
        .inner_margin(egui::Margin::same(10))
}

pub fn version_chrome_frame(theme: &LauncherTheme) -> Frame {
    Frame::new()
        .fill(BUTTON_FILL)
        .stroke(Stroke::new(1.0_f32, theme.accent))
        .corner_radius(CornerRadius::ZERO)
        .inner_margin(egui::Margin::symmetric(4, 4))
}

/// Compact accent tab / pill. Selected uses stronger glow chrome.
pub fn accent_tab(ui: &mut Ui, selected: bool, label: &str, theme: &LauncherTheme) -> Response {
    let font = FontId::proportional(14.0);
    let galley = ui
        .painter()
        .layout_no_wrap(label.to_owned(), font.clone(), Color32::WHITE);
    let size = egui::vec2((galley.size().x + 22.0).max(56.0), 30.0);
    let (rect, response) = ui.allocate_exact_size(size, Sense::click());
    let hovered = response.hovered();
    let fill = if selected || hovered {
        BUTTON_FILL_EMPHASIS
    } else {
        BUTTON_FILL
    };
    paint_accent_chrome(
        ui.painter(),
        rect,
        hovered || selected,
        selected,
        fill,
        theme,
    );
    ui.painter().text(
        rect.center(),
        egui::Align2::CENTER_CENTER,
        label,
        font,
        Color32::WHITE,
    );
    response
}

pub fn accent_button_compact<'a>(
    label: &'a str,
    theme: &'a LauncherTheme,
    min_width: f32,
) -> AccentButton<'a> {
    AccentButton {
        label,
        theme,
        emphasis: false,
        min_width,
        exact_width: false,
        height: 30.0,
    }
}

/// Paint a small downward chevron (ASCII-free) at `center`.
pub fn paint_chevron_down(painter: &egui::Painter, center: egui::Pos2, color: Color32) {
    let size = 4.0_f32;
    painter.line_segment(
        [
            egui::pos2(center.x - size, center.y - size * 0.4),
            egui::pos2(center.x, center.y + size * 0.6),
        ],
        Stroke::new(1.5_f32, color),
    );
    painter.line_segment(
        [
            egui::pos2(center.x + size, center.y - size * 0.4),
            egui::pos2(center.x, center.y + size * 0.6),
        ],
        Stroke::new(1.5_f32, color),
    );
}