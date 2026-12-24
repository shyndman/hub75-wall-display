//! TrueType text rasterizer for rigid fluid obstacles on the 512×64 LED display.
//!
//! Embeds Roboto Bold so the fluid scene runs identically regardless of working
//! directory, lays out phrases with kerning, automatically scales down long
//! phrases to preserve outer fluid channels, and thresholds glyph coverage into
//! a binary solid mask consumed by `FluidSim::set_obstacle`.

use ab_glyph::{Font, FontRef, PxScale, Rect, ScaleFont, point};

use crate::sim::{HEIGHT, WIDTH};

static ROBOTO_BOLD: &[u8] = include_bytes!("../assets/Roboto-Bold.ttf");

/// Default glyph height in pixels on the 64-pixel-tall display.
const TARGET_PX_HEIGHT: f32 = 52.0;
/// Minimum fluid channel kept clear on the left and right edges.
const HORIZ_MARGIN: f32 = 16.0;
/// Minimum fluid channel kept clear on the top and bottom edges.
const VERT_MARGIN: f32 = 4.0;
/// Alpha coverage cutoff turning anti-aliased glyph outlines into rigid solid cells.
const COVERAGE_THRESHOLD: f32 = 0.45;

/// Rasterizes centered strings using the embedded Roboto Bold font into a solid mask.
pub struct TextRasterizer {
    font: FontRef<'static>,
}

impl TextRasterizer {
    /// Creates a rasterizer backed by the embedded Roboto Bold TTF.
    pub fn new() -> Self {
        let font = FontRef::try_from_slice(ROBOTO_BOLD).expect("embedded Roboto-Bold.ttf is valid");
        Self { font }
    }

    /// Clears `mask` and rasterizes `text` centered inside the 512×64 display,
    /// scaling down automatically if the phrase would exceed the horizontal margin.
    pub fn rasterize_centered(&self, text: &str, mask: &mut [bool; WIDTH * HEIGHT]) {
        mask.fill(false);

        let (mut outlined, mut bounds) = self.layout_glyphs(text, TARGET_PX_HEIGHT);
        let Some(b) = bounds else {
            return;
        };

        let max_w = WIDTH as f32 - 2.0 * HORIZ_MARGIN;
        let max_h = HEIGHT as f32 - 2.0 * VERT_MARGIN;
        let shrink = (max_w / b.width().max(1.0)).min(max_h / b.height().max(1.0));
        if shrink < 1.0 {
            (outlined, bounds) = self.layout_glyphs(text, TARGET_PX_HEIGHT * shrink);
        }

        let Some(b) = bounds else {
            return;
        };

        let shift_x = ((WIDTH as f32 - b.width()) * 0.5 - b.min.x).round() as isize;
        let shift_y = ((HEIGHT as f32 - b.height()) * 0.5 - b.min.y).round() as isize;

        for glyph in outlined {
            let gb = glyph.px_bounds();
            let ox = gb.min.x as isize + shift_x;
            let oy = gb.min.y as isize + shift_y;
            glyph.draw(|gx, gy, coverage| {
                if coverage < COVERAGE_THRESHOLD {
                    return;
                }
                let x = ox + gx as isize;
                let y = oy + gy as isize;
                if x >= 1 && x < (WIDTH - 1) as isize && y >= 1 && y < (HEIGHT - 1) as isize {
                    mask[y as usize * WIDTH + x as usize] = true;
                }
            });
        }
    }

    /// Lays out `text` at `scale_px` with kerning and returns the outlined glyphs
    /// alongside their tight combined inked bounding box, or `None` if blank.
    fn layout_glyphs(&self, text: &str, scale_px: f32) -> (Vec<ab_glyph::OutlinedGlyph>, Option<Rect>) {
        let scaled = self.font.as_scaled(PxScale::from(scale_px));
        let mut cursor_x = 0.0f32;
        let baseline_y = scaled.ascent();
        let mut prev_id = None;
        let mut outlined = Vec::with_capacity(text.len());
        let mut bounds: Option<Rect> = None;

        for ch in text.chars() {
            let id = scaled.glyph_id(ch);
            if let Some(prev) = prev_id {
                cursor_x += scaled.kern(prev, id);
            }
            let glyph = id.with_scale_and_position(scale_px, point(cursor_x, baseline_y));
            if let Some(og) = self.font.outline_glyph(glyph) {
                let gb = og.px_bounds();
                bounds = Some(match bounds {
                    Some(b) => Rect {
                        min: point(b.min.x.min(gb.min.x), b.min.y.min(gb.min.y)),
                        max: point(b.max.x.max(gb.max.x), b.max.y.max(gb.max.y)),
                    },
                    None => gb,
                });
                outlined.push(og);
            }
            cursor_x += scaled.h_advance(id);
            prev_id = Some(id);
        }

        (outlined, bounds)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rasterizes_centered_phrase_within_margins() {
        let rasterizer = TextRasterizer::new();
        let mut mask = vec![false; WIDTH * HEIGHT];
        let mask_arr: &mut [bool; WIDTH * HEIGHT] = mask.as_mut_slice().try_into().unwrap();
        rasterizer.rasterize_centered("HELLO", mask_arr);

        let mut min_x = WIDTH;
        let mut max_x = 0;
        let mut min_y = HEIGHT;
        let mut max_y = 0;
        let mut count = 0usize;
        for y in 0..HEIGHT {
            for x in 0..WIDTH {
                if mask_arr[y * WIDTH + x] {
                    min_x = min_x.min(x);
                    max_x = max_x.max(x);
                    min_y = min_y.min(y);
                    max_y = max_y.max(y);
                    count += 1;
                }
            }
        }

        assert!(count > 500, "expected substantial glyph coverage, got {count}");
        assert!(min_x >= 1 && max_x < WIDTH - 1);
        assert!(min_y >= 1 && max_y < HEIGHT - 1);
        let center_x = (min_x + max_x) as f32 * 0.5;
        let center_y = (min_y + max_y) as f32 * 0.5;
        assert!((center_x - WIDTH as f32 * 0.5).abs() < 4.0);
        assert!((center_y - HEIGHT as f32 * 0.5).abs() < 4.0);
    }

    #[test]
    fn long_phrase_scales_to_fit_width() {
        let rasterizer = TextRasterizer::new();
        let mut mask = vec![false; WIDTH * HEIGHT];
        let mask_arr: &mut [bool; WIDTH * HEIGHT] = mask.as_mut_slice().try_into().unwrap();
        rasterizer.rasterize_centered("SUPER LONG PHRASE THAT MUST FIT ON MATRIX", mask_arr);

        let mut min_x = WIDTH;
        let mut max_x = 0;
        for y in 0..HEIGHT {
            for x in 0..WIDTH {
                if mask_arr[y * WIDTH + x] {
                    min_x = min_x.min(x);
                    max_x = max_x.max(x);
                }
            }
        }

        assert!(min_x >= (HORIZ_MARGIN as usize) - 2);
        assert!(max_x <= WIDTH - (HORIZ_MARGIN as usize) + 2);
    }
}
