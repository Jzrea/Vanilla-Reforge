//! Generals Reforged launcher chrome: accent sampling from splash art and custom widgets.

use crate::catalog::ColorsInformation;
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

/// Build chrome from GenLauncher `ColorsInformation` when the YAML provides it.
/// Prefers border/active for accent+glow; selection colors fill gaps.
pub fn theme_from_colors_information(colors: &ColorsInformation) -> Option<LauncherTheme> {
    let accent = parse_css_color(&colors.border_color)
        .or_else(|| parse_css_color(&colors.active_color))
        .or_else(|| parse_css_color(&colors.button_selection_color))?;
    let glow = parse_css_color(&colors.active_color)
        .or_else(|| parse_css_color(&colors.list_selection_color1))
        .unwrap_or_else(|| lighten(accent, 40));
    let panel_fill = parse_css_color(&colors.dark_background).unwrap_or(FALLBACK_DARK);
    let button_fill = parse_css_color(&colors.dark_fill_color)
        .map(|c| Color32::from_rgb(
            (u16::from(c.r()) / 3).min(255) as u8,
            (u16::from(c.g()) / 3).min(255) as u8,
            (u16::from(c.b()) / 3).min(255) as u8,
        ))
        .unwrap_or(BUTTON_FILL);
    Some(LauncherTheme {
        accent,
        glow,
        panel_fill,
        button_fill,
    })
}

/// Parse `#RRGGBB`, `#AARRGGBB` (WPF), or common named colors used in GenLauncher YAML.
pub fn parse_css_color(raw: &str) -> Option<Color32> {
    let s = raw.trim();
    if s.is_empty() {
        return None;
    }
    match s.to_ascii_lowercase().as_str() {
        "white" => return Some(Color32::WHITE),
        "black" => return Some(Color32::BLACK),
        "darkgray" | "darkgrey" => return Some(Color32::DARK_GRAY),
        "gray" | "grey" => return Some(Color32::GRAY),
        _ => {}
    }
    let hex = s.trim_start_matches('#');
    let parse_byte = |i: usize| u8::from_str_radix(hex.get(i..i + 2)?, 16).ok();
    match hex.len() {
        6 => Some(Color32::from_rgb(
            parse_byte(0)?,
            parse_byte(2)?,
            parse_byte(4)?,
        )),
        8 => {
            // WPF / GenLauncher: AARRGGBB — keep RGB for opaque chrome.
            Some(Color32::from_rgb(
                parse_byte(2)?,
                parse_byte(4)?,
                parse_byte(6)?,
            ))
        }
        _ => None,
    }
}

fn lighten(c: Color32, amount: u8) -> Color32 {
    Color32::from_rgb(
        c.r().saturating_add(amount),
        c.g().saturating_add(amount),
        c.b().saturating_add(amount),
    )
}

/// Sample dominant accent + brighter glow from splash / banner pixels.
/// Uses vivid chromatic colors by default (ROTR reds, etc.). Cool Generals blues
/// win only when they are a large share of midtones — sparse blue fog must not
/// turn warm mod chrome gray.
pub fn sample_from_image(image: &DynamicImage) -> LauncherTheme {
    let thumb = image.thumbnail(96, 96);
    let rgba = thumb.to_rgba8();

    let mut cool_mid: Vec<(u32, u32, u32, u32)> = Vec::new();
    let mut cool_bright: Vec<(u32, u32, u32, u32)> = Vec::new();
    let mut chroma_mid: Vec<(u32, u32, u32, u32)> = Vec::new();
    let mut chroma_bright: Vec<(u32, u32, u32, u32)> = Vec::new();
    let mut vivid_mid: Vec<(u32, u32, u32, u32)> = Vec::new();
    let mut vivid_bright: Vec<(u32, u32, u32, u32)> = Vec::new();

    for pixel in rgba.pixels() {
        let [r, g, b, a] = pixel.0;
        if a < 96 {
            continue;
        }
        let lum = 0.299 * f32::from(r) + 0.587 * f32::from(g) + 0.114 * f32::from(b);
        if !(40.0..=230.0).contains(&lum) {
            continue;
        }
        let max_c = r.max(g).max(b);
        let min_c = r.min(g).min(b);
        let sat = u16::from(max_c.saturating_sub(min_c));
        let sample = (u32::from(r), u32::from(g), u32::from(b), u32::from(a));
        let cool = f32::from(b) >= f32::from(r) * 0.88 && b >= g.saturating_sub(14);
        if cool && sat >= 24 {
            cool_mid.push(sample);
            if lum >= 100.0 {
                cool_bright.push(sample);
            }
        }
        // Ignore near-gray so accents stay colorful (avoids drab selection chrome).
        if sat >= 36 {
            chroma_mid.push(sample);
            if lum >= 90.0 {
                chroma_bright.push(sample);
            }
        }
        if sat >= 64 {
            vivid_mid.push(sample);
            if lum >= 90.0 {
                vivid_bright.push(sample);
            }
        }
    }

    // Cool only when it clearly dominates (vanilla Install_Final blues).
    let use_cool = !cool_mid.is_empty() && cool_mid.len() * 2 >= chroma_mid.len().max(1);
    let accent = if use_cool {
        average_rgb(&cool_mid)
            .or_else(|| average_rgb(&vivid_mid))
            .or_else(|| average_rgb(&chroma_mid))
    } else {
        average_rgb(&vivid_mid)
            .or_else(|| average_rgb(&chroma_mid))
            .or_else(|| average_rgb(&cool_mid))
    }
    .unwrap_or([72, 148, 210]);
    let glow_src = if use_cool {
        average_rgb(&cool_bright)
            .or_else(|| average_rgb(&vivid_bright))
            .or_else(|| average_rgb(&chroma_bright))
    } else {
        average_rgb(&vivid_bright)
            .or_else(|| average_rgb(&chroma_bright))
            .or_else(|| average_rgb(&cool_bright))
    }
    .unwrap_or([
        accent[0].saturating_add(40).min(255),
        accent[1].saturating_add(32).min(255),
        accent[2].saturating_add(28).min(255),
    ]);

    let accent = boost_chroma(accent);
    let glow_src = boost_chroma(glow_src);

    LauncherTheme {
        accent: Color32::from_rgb(accent[0], accent[1], accent[2]),
        glow: Color32::from_rgb(glow_src[0], glow_src[1], glow_src[2]),
        panel_fill: FALLBACK_DARK,
        button_fill: BUTTON_FILL,
    }
}

/// Push a muted sample away from gray so strokes read on dark panels.
fn boost_chroma(rgb: [u8; 3]) -> [u8; 3] {
    let max_c = rgb[0].max(rgb[1]).max(rgb[2]);
    let min_c = rgb[0].min(rgb[1]).min(rgb[2]);
    let sat = max_c.saturating_sub(min_c);
    if sat >= 48 || max_c < 24 {
        return rgb;
    }
    let lift = 48u16.saturating_sub(u16::from(sat));
    let mut out = rgb;
    for c in &mut out {
        if *c == max_c {
            *c = (*c as u16).saturating_add(lift).min(255) as u8;
        } else if *c > min_c {
            *c = (*c as u16).saturating_add(lift / 3).min(255) as u8;
        }
    }
    out
}

/// Card banner strip height from width ÷ image aspect (width/height).
/// GenLauncher `UIImageSourceLink` art is typically wide (~2.8:1–4:1).
pub fn banner_height_for_aspect(width: f32, aspect_w_over_h: f32) -> f32 {
    let aspect = aspect_w_over_h.clamp(1.6, 5.0);
    (width / aspect).clamp(120.0, 220.0)
}

/// Fallback when banner texture is not loaded yet (~3.2:1 UIImage).
pub fn banner_height_fallback(width: f32) -> f32 {
    banner_height_for_aspect(width, 3.2)
}

fn accent_chroma(theme: &LauncherTheme) -> u16 {
    let a = theme.accent;
    let max_c = a.r().max(a.g()).max(a.b());
    let min_c = a.r().min(a.g()).min(a.b());
    u16::from(max_c.saturating_sub(min_c))
}

/// Prefer the theme whose accent is more saturated (banner vs muddy splash fog).
pub fn prefer_vivid_theme(primary: LauncherTheme, alternate: Option<LauncherTheme>) -> LauncherTheme {
    match alternate {
        Some(other) if accent_chroma(&other) > accent_chroma(&primary) => other,
        _ => primary,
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
    // Midtone fill so slider rails / checkbox wells read on dark panels (not near-black).
    visuals.widgets.inactive.bg_fill = Color32::from_rgb(36, 44, 58);
    visuals.widgets.inactive.fg_stroke = Stroke::new(1.5_f32, theme.accent);
    visuals.widgets.inactive.bg_stroke = Stroke::new(1.0_f32, theme.accent);
    visuals.widgets.hovered.bg_fill = theme.accent;
    visuals.widgets.hovered.fg_stroke = Stroke::new(1.75_f32, theme.glow);
    visuals.widgets.hovered.bg_stroke = Stroke::new(1.0_f32, theme.glow);
    visuals.widgets.active.bg_fill = theme.glow;
    visuals.widgets.active.fg_stroke = Stroke::new(2.0_f32, Color32::WHITE);
    visuals.widgets.active.bg_stroke = Stroke::new(1.25_f32, theme.glow);
    visuals.widgets.open.bg_fill = theme.button_fill;
    visuals.selection.bg_fill = theme.accent.gamma_multiply(0.55);
    visuals.selection.stroke.color = theme.glow;
    visuals.hyperlink_color = theme.glow;
    visuals.warn_fg_color = theme.glow;
    visuals.override_text_color = Some(Color32::WHITE);
    visuals.window_corner_radius = CornerRadius::ZERO;
    visuals.menu_corner_radius = CornerRadius::ZERO;
    visuals.collapsing_header_frame = true;
    visuals.slider_trailing_fill = true;
    visuals.handle_shape = egui::style::HandleShape::Circle;
    ctx.set_visuals(visuals);
    ctx.style_mut(|style| {
        style.spacing.slider_rail_height = 10.0;
    });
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

/// Grayscale banner full-bleed, then color reveal clipped to `progress` width (0..=1).
pub fn paint_banner_download_progress(
    painter: &egui::Painter,
    color_tex: &egui::TextureHandle,
    gray_tex: &egui::TextureHandle,
    rect: egui::Rect,
    progress: f32,
) {
    paint_hero_cover(painter, gray_tex, rect);
    let p = progress.clamp(0.0, 1.0);
    if p <= 0.001 {
        return;
    }
    let mut clip = rect;
    clip.max.x = rect.min.x + rect.width() * p;
    let clipped = painter.with_clip_rect(clip.intersect(painter.clip_rect()));
    paint_hero_cover(&clipped, color_tex, rect);
}

/// List-row progress meter: muted base with accent fill for `progress` width (0..=1).
pub fn paint_row_download_progress(
    painter: &egui::Painter,
    row_rect: egui::Rect,
    theme: &LauncherTheme,
    progress: f32,
) {
    painter.rect_filled(row_rect, 0.0, Color32::from_rgb(8, 8, 10));
    let fill_w = (row_rect.width() * progress.clamp(0.0, 1.0)).max(0.0);
    if fill_w > 0.5 {
        let fill = egui::Rect::from_min_size(row_rect.min, egui::vec2(fill_w, row_rect.height()));
        let accent = theme.accent;
        painter.rect_filled(
            fill.shrink(1.0),
            0.0,
            Color32::from_rgba_unmultiplied(accent.r(), accent.g(), accent.b(), 160),
        );
    }
    painter.rect_stroke(
        row_rect,
        0.0,
        Stroke::new(1.0_f32, theme.accent),
        StrokeKind::Inside,
    );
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
    accent_group_frame_selected(theme, false)
}

/// Settings-style group chrome; selected uses glow stroke + soft accent wash
/// so the whole card reads as selected in the active splash theme (not gray).
pub fn accent_group_frame_selected(theme: &LauncherTheme, selected: bool) -> Frame {
    let stroke = if selected {
        Stroke::new(2.0_f32, theme.glow)
    } else {
        Stroke::new(1.0_f32, theme.accent)
    };
    let fill = if selected {
        let a = theme.accent;
        Color32::from_rgb(
            (12u16 + u16::from(a.r()) / 4).min(255) as u8,
            (14u16 + u16::from(a.g()) / 4).min(255) as u8,
            (18u16 + u16::from(a.b()) / 4).min(255) as u8,
        )
    } else {
        Color32::from_rgb(12, 14, 18)
    };
    Frame::new()
        .fill(fill)
        .stroke(stroke)
        .corner_radius(CornerRadius::ZERO)
        .inner_margin(egui::Margin::same(8))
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

#[cfg(test)]
mod tests {
    use super::*;
    use crate::catalog::ColorsInformation;

    #[test]
    fn parses_rrggbb_and_aarrggbb() {
        assert_eq!(
            parse_css_color("#f7e75a"),
            Some(Color32::from_rgb(0xf7, 0xe7, 0x5a))
        );
        // WPF AARRGGBB — RGB only
        assert_eq!(
            parse_css_color("#b36c3b0b"),
            Some(Color32::from_rgb(0x6c, 0x3b, 0x0b))
        );
        assert_eq!(parse_css_color("White"), Some(Color32::WHITE));
    }

    #[test]
    fn theme_from_contra_palette() {
        let colors = ColorsInformation {
            border_color: "#f7e75a".into(),
            active_color: "#ffd700".into(),
            dark_fill_color: "#633000".into(),
            dark_background: "#000000".into(),
            ..ColorsInformation::default()
        };
        let theme = theme_from_colors_information(&colors).expect("theme");
        assert_eq!(theme.accent, Color32::from_rgb(0xf7, 0xe7, 0x5a));
        assert_eq!(theme.glow, Color32::from_rgb(0xff, 0xd7, 0x00));
        assert_eq!(theme.panel_fill, Color32::BLACK);
    }
}