//! Compile-time generator for precomputed per-glyph outward vector-curve normals.
//!
//! Reads `assets/Roboto-Bold.ttf`, flattens each printable ASCII glyph's exact
//! `ab_glyph` outline curves at `TARGET_PX_HEIGHT`, and integrates outward unit
//! normals weighted by a smooth Gaussian kernel over a padded halo tile. Writes
//! `glyph_normals.bin` (quantized `i8` `(nx, ny)` pairs) and
//! `glyph_normals_consts.rs` into `OUT_DIR` so runtime phrase rasterization can
//! stamp smooth curve normals without raster staircase aliasing.

use std::env;
use std::f32::consts::TAU;
use std::fs;
use std::path::Path;

use ab_glyph::{Font, FontRef, OutlineCurve, Point, PxScale, ScaleFont, point};

/// Default glyph height in pixels on the 64-pixel-tall display.
const TARGET_PX_HEIGHT: f32 = 52.0;
/// Printable ASCII range baked into `glyph_normals.bin`.
const ASCII_FIRST: u8 = 32;
const ASCII_LAST: u8 = 126;
const ASCII_COUNT: usize = (ASCII_LAST - ASCII_FIRST + 1) as usize;
/// Pixel padding around each glyph's inked bounding box for its normal halo.
const HALO_PAD: isize = 6;
/// Gaussian standard deviation (in pixels) for normal-halo integration.
const NORMAL_SIGMA: f32 = 1.8;
/// Maximum flattened chord length (in pixels) when subdividing Bézier curves.
const CHORD_MAX_PX: f32 = 0.5;
/// Minimum chord length (in pixels) below which degenerate line segments are skipped.
const MIN_CHORD_LEN: f32 = 1e-4;
/// Minimum and maximum subdivision steps when flattening quadratic/cubic Bézier curves.
const CURVE_STEPS_MIN: f32 = 2.0;
const CURVE_STEPS_MAX: f32 = 64.0;
/// Quantization scale mapping unit-range `[-1.0, 1.0]` normal components into `i8`.
const NORMAL_QUANT_SCALE: f32 = 127.0;
/// Header bytes per glyph entry: `(w: u16, h: u16, offset: u32)`.
const HEADER_ENTRY_BYTES: usize = 8;

struct GlyphTile {
    w: u16,
    h: u16,
    /// Row-major quantized `(nx, ny)` pairs in `[-127, 127]`.
    data: Vec<u8>,
}

fn main() {
    println!("cargo:rerun-if-changed=assets/Roboto-Bold.ttf");
    println!("cargo:rerun-if-changed=build.rs");

    let font_bytes = fs::read("assets/Roboto-Bold.ttf").expect("read assets/Roboto-Bold.ttf");
    let font = FontRef::try_from_slice(&font_bytes).expect("parse assets/Roboto-Bold.ttf");
    let scale_factor = font
        .as_scaled(PxScale::from(TARGET_PX_HEIGHT))
        .scale_factor();

    let mut headers = Vec::with_capacity(ASCII_COUNT * HEADER_ENTRY_BYTES);
    let mut payload = Vec::new();

    for code in ASCII_FIRST..=ASCII_LAST {
        let tile = build_glyph_tile(&font, code as char, scale_factor);
        let offset = u32::try_from(payload.len()).expect("glyph normal table exceeds u32 offset");
        headers.extend_from_slice(&tile.w.to_le_bytes());
        headers.extend_from_slice(&tile.h.to_le_bytes());
        headers.extend_from_slice(&offset.to_le_bytes());
        payload.extend_from_slice(&tile.data);
    }

    let out_dir = env::var("OUT_DIR").expect("OUT_DIR set by Cargo");
    let out_path = Path::new(&out_dir);

    headers.extend_from_slice(&payload);
    fs::write(out_path.join("glyph_normals.bin"), &headers).expect("write glyph_normals.bin");

    let consts = format!(
        "const TARGET_PX_HEIGHT: f32 = {TARGET_PX_HEIGHT:.1};\n\
         const NORMAL_HALO_PAD: isize = {HALO_PAD};\n\
         const NORMAL_ASCII_FIRST: u8 = {ASCII_FIRST};\n\
         const NORMAL_ASCII_COUNT: usize = {ASCII_COUNT};\n\
         const NORMAL_HEADER_ENTRY_BYTES: usize = {HEADER_ENTRY_BYTES};\n\
         const NORMAL_QUANT_SCALE: f32 = {NORMAL_QUANT_SCALE:.1};\n"
    );
    fs::write(out_path.join("glyph_normals_consts.rs"), consts)
        .expect("write glyph_normals_consts.rs");
}

/// Builds one glyph's padded outward-normal tile by flattening its TrueType
/// outline curves, integrating Gaussian-weighted normals, and quantizing to `i8`.
fn build_glyph_tile(
    font: &FontRef<'_>,
    ch: char,
    scale_factor: ab_glyph::PxScaleFactor,
) -> GlyphTile {
    let empty = GlyphTile {
        w: 0,
        h: 0,
        data: Vec::new(),
    };
    let Some(outline) = font.outline(font.glyph_id(ch)) else {
        return empty;
    };
    let px_bounds = outline.px_bounds(scale_factor, point(0.0, 0.0));
    let (bw, bh) = (px_bounds.width() as usize, px_bounds.height() as usize);
    if bw == 0 || bh == 0 {
        return empty;
    }

    let offset = point(-px_bounds.min.x, -px_bounds.min.y);
    let to_px = |p: Point| {
        point(
            p.x * scale_factor.horizontal + offset.x,
            p.y * -scale_factor.vertical + offset.y,
        )
    };
    let mut chords = Vec::new();
    for curve in &outline.curves {
        flatten_curve(curve, to_px, &mut chords);
    }
    if chords.is_empty() {
        return empty;
    }

    // Green's theorem signed area aligns outer-contour and inner-hole winding.
    let signed_area2: f32 = chords
        .iter()
        .map(|&(p0, p1)| p0.x * p1.y - p1.x * p0.y)
        .sum();
    let winding_sign = if signed_area2 >= 0.0 { 1.0 } else { -1.0 };
    let pad = HALO_PAD as usize;
    let (tw, th) = (bw + 2 * pad, bh + 2 * pad);
    let (mut nx, mut ny) = (vec![0.0f32; tw * th], vec![0.0f32; tw * th]);
    splat_chords(&chords, winding_sign, tw, th, &mut nx, &mut ny);

    let data: Vec<u8> = nx
        .iter()
        .zip(&ny)
        .flat_map(|(&x, &y)| {
            [
                (x.clamp(-1.0, 1.0) * NORMAL_QUANT_SCALE).round() as i8 as u8,
                (y.clamp(-1.0, 1.0) * NORMAL_QUANT_SCALE).round() as i8 as u8,
            ]
        })
        .collect();

    GlyphTile {
        w: u16::try_from(tw).expect("glyph tile width fits u16"),
        h: u16::try_from(th).expect("glyph tile height fits u16"),
        data,
    }
}

/// Integrates arc-length-weighted outward normals across the padded tile using
/// `K(r) = exp(-r^2 / (2 sigma^2)) / (sqrt(2 pi) sigma)` so an infinite straight
/// edge peaks at unit magnitude `1.0`, corners average onto the bisector, and
/// opposing faces cancel smoothly toward zero.
fn splat_chords(
    chords: &[(Point, Point)],
    winding_sign: f32,
    tw: usize,
    th: usize,
    nx: &mut [f32],
    ny: &mut [f32],
) {
    let inv_two_sigma2 = 0.5 / (NORMAL_SIGMA * NORMAL_SIGMA);
    let norm_coeff = 1.0 / (TAU.sqrt() * NORMAL_SIGMA);
    let pad_f = HALO_PAD as f32;
    let radius = HALO_PAD as f32;
    let r2_max = radius * radius;

    for &(p0, p1) in chords {
        // Outward normal multiplied by chord arc length ds: `|dn| == ds`.
        let dnx = winding_sign * (p1.y - p0.y) * norm_coeff;
        let dny = winding_sign * (p0.x - p1.x) * norm_coeff;
        let mx = 0.5 * (p0.x + p1.x);
        let my = 0.5 * (p0.y + p1.y);

        let tx_min = ((mx - radius + pad_f).floor() as isize).max(0) as usize;
        let tx_max = ((mx + radius + pad_f).ceil() as isize).min(tw as isize - 1) as usize;
        let ty_min = ((my - radius + pad_f).floor() as isize).max(0) as usize;
        let ty_max = ((my + radius + pad_f).ceil() as isize).min(th as isize - 1) as usize;

        for ty in ty_min..=ty_max {
            let py = ty as f32 - pad_f + 0.5;
            let dy = py - my;
            let dy2 = dy * dy;
            let row = ty * tw;
            for tx in tx_min..=tx_max {
                let px = tx as f32 - pad_f + 0.5;
                let dx = px - mx;
                let r2 = dx * dx + dy2;
                if r2 <= r2_max {
                    let w = (-r2 * inv_two_sigma2).exp();
                    nx[row + tx] += dnx * w;
                    ny[row + tx] += dny * w;
                }
            }
        }
    }
}

/// Subdivides one TrueType outline segment (line, quadratic, or cubic Bézier)
/// into pixel-space chords of at most `CHORD_MAX_PX` length.
fn flatten_curve(
    curve: &OutlineCurve,
    to_px: impl Fn(Point) -> Point,
    out: &mut Vec<(Point, Point)>,
) {
    let mut emit = |start: Point, steps: usize, eval: &dyn Fn(f32) -> Point| {
        let mut prev = start;
        for s in 1..=steps {
            let cur = eval(s as f32 / steps as f32);
            out.push((prev, cur));
            prev = cur;
        }
    };

    match *curve {
        OutlineCurve::Line(p0, p1) => {
            let (a, b) = (to_px(p0), to_px(p1));
            let len = dist(a, b);
            if len > MIN_CHORD_LEN {
                let steps = (len / CHORD_MAX_PX).ceil().max(1.0) as usize;
                emit(a, steps, &|t| {
                    point(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t)
                });
            }
        }
        OutlineCurve::Quad(p0, p1, p2) => {
            let (a, b, c) = (to_px(p0), to_px(p1), to_px(p2));
            let steps = curve_steps(dist(a, b) + dist(b, c));
            emit(a, steps, &|t| {
                let u = 1.0 - t;
                point(
                    u * u * a.x + 2.0 * u * t * b.x + t * t * c.x,
                    u * u * a.y + 2.0 * u * t * b.y + t * t * c.y,
                )
            });
        }
        OutlineCurve::Cubic(p0, p1, p2, p3) => {
            let (a, b, c, d) = (to_px(p0), to_px(p1), to_px(p2), to_px(p3));
            let steps = curve_steps(dist(a, b) + dist(b, c) + dist(c, d));
            emit(a, steps, &|t| {
                let u = 1.0 - t;
                point(
                    u * u * u * a.x
                        + 3.0 * u * u * t * b.x
                        + 3.0 * u * t * t * c.x
                        + t * t * t * d.x,
                    u * u * u * a.y
                        + 3.0 * u * u * t * b.y
                        + 3.0 * u * t * t * c.y
                        + t * t * t * d.y,
                )
            });
        }
    }
}

fn curve_steps(poly_len: f32) -> usize {
    (poly_len / CHORD_MAX_PX)
        .ceil()
        .clamp(CURVE_STEPS_MIN, CURVE_STEPS_MAX) as usize
}

fn dist(a: Point, b: Point) -> f32 {
    (b.x - a.x).hypot(b.y - a.y)
}
