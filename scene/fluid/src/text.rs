//! TrueType text rasterizer for rigid fluid obstacles on the 512×64 LED display.
//!
//! Embeds Roboto Bold so the fluid scene runs identically regardless of working
//! directory, lays out phrases with kerning, automatically scales down long
//! phrases to preserve outer fluid channels, and outputs per-pixel `0.0–1.0`
//! glyph coverage consumed by `FluidSim::set_obstacle` (full pixels act as
//! rigid walls while partial edge pixels stay open fluid and attenuate output).

use ab_glyph::{Font, FontRef, PxScale, Rect, ScaleFont, point};

use crate::sim::{HEIGHT, WIDTH};

static ROBOTO_BOLD: &[u8] = include_bytes!("../assets/Roboto-Bold.ttf");

/// Default glyph height in pixels on the 64-pixel-tall display.
const TARGET_PX_HEIGHT: f32 = 52.0;
/// Minimum fluid channel kept clear on the left and right edges.
const HORIZ_MARGIN: f32 = 16.0;
/// Minimum fluid channel kept clear on the top and bottom edges.
const VERT_MARGIN: f32 = 4.0;

/// Pixel bounding span of a rasterized phrase in 512×64 display coordinates.
#[derive(Copy, Clone, Debug, PartialEq, Eq)]
pub struct TextBounds {
    /// Leftmost inked pixel column.
    pub min_x: usize,
    /// Rightmost inked pixel column.
    pub max_x: usize,
    /// Vertical midpoint of the inked phrase.
    pub center_y: usize,
}

impl TextBounds {
    /// Returns evenly spaced x-coordinates spanning `min_x..=max_x` at roughly
    /// `spacing` pixels apart (returning a single midpoint when `min_x == max_x`).
    pub fn centerline_xs(&self, spacing: usize) -> Vec<usize> {
        let span = self.max_x - self.min_x;
        if span == 0 {
            return vec![self.min_x];
        }
        let intervals = (span / spacing).max(1);
        (0..=intervals)
            .map(|i| self.min_x + (span * i) / intervals)
            .collect()
    }
}

/// Rasterizes centered strings using the embedded Roboto Bold font into a coverage mask.
pub struct TextRasterizer {
    font: FontRef<'static>,
}

impl TextRasterizer {
    /// Creates a rasterizer backed by the embedded Roboto Bold TTF.
    pub fn new() -> Self {
        let font = FontRef::try_from_slice(ROBOTO_BOLD).expect("embedded Roboto-Bold.ttf is valid");
        Self { font }
    }

    /// Clears `coverage` and rasterizes `text` centered inside the 512×64 display
    /// with per-pixel alpha coverage in `0.0..=1.0`, scaling down automatically
    /// if the phrase would exceed the horizontal margin.
    pub fn rasterize_centered(
        &self,
        text: &str,
        coverage: &mut [f32; WIDTH * HEIGHT],
    ) -> Option<TextBounds> {
        coverage.fill(0.0);

        let (mut outlined, mut bounds) = self.layout_glyphs(text, TARGET_PX_HEIGHT);
        let b = bounds?;

        let max_w = WIDTH as f32 - 2.0 * HORIZ_MARGIN;
        let max_h = HEIGHT as f32 - 2.0 * VERT_MARGIN;
        let shrink = (max_w / b.width().max(1.0)).min(max_h / b.height().max(1.0));
        if shrink < 1.0 {
            (outlined, bounds) = self.layout_glyphs(text, TARGET_PX_HEIGHT * shrink);
        }

        let b = bounds?;
        let shift_x = ((WIDTH as f32 - b.width()) * 0.5 - b.min.x).round() as isize;
        let shift_y = ((HEIGHT as f32 - b.height()) * 0.5 - b.min.y).round() as isize;

        let (mut min_x, mut max_x, mut min_y, mut max_y) = (WIDTH, 0, HEIGHT, 0);
        for glyph in outlined {
            let gb = glyph.px_bounds();
            let ox = gb.min.x as isize + shift_x;
            let oy = gb.min.y as isize + shift_y;
            glyph.draw(|gx, gy, c| {
                let c = c.clamp(0.0, 1.0);
                if c <= 0.0 {
                    return;
                }
                let x = ox + gx as isize;
                let y = oy + gy as isize;
                if x >= 1 && x < (WIDTH - 1) as isize && y >= 1 && y < (HEIGHT - 1) as isize {
                    let (xu, yu) = (x as usize, y as usize);
                    let idx = yu * WIDTH + xu;
                    coverage[idx] = coverage[idx].max(c);
                    min_x = min_x.min(xu);
                    max_x = max_x.max(xu);
                    min_y = min_y.min(yu);
                    max_y = max_y.max(yu);
                }
            });
        }

        (min_x <= max_x).then_some(TextBounds {
            min_x,
            max_x,
            center_y: (min_y + max_y) / 2,
        })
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
        let mut coverage = vec![0.0f32; WIDTH * HEIGHT];
        let cov_arr: &mut [f32; WIDTH * HEIGHT] = coverage.as_mut_slice().try_into().unwrap();
        let bounds = rasterizer
            .rasterize_centered("HELLO", cov_arr)
            .expect("non-empty phrase produces bounds");

        let mut min_x = WIDTH;
        let mut max_x = 0;
        let mut min_y = HEIGHT;
        let mut max_y = 0;
        let mut full_count = 0usize;
        let mut partial_count = 0usize;
        for y in 0..HEIGHT {
            for x in 0..WIDTH {
                let c = cov_arr[y * WIDTH + x];
                if c > 0.0 {
                    min_x = min_x.min(x);
                    max_x = max_x.max(x);
                    min_y = min_y.min(y);
                    max_y = max_y.max(y);
                    if c >= crate::obstacle::SOLID_COVERAGE_MIN {
                        full_count += 1;
                    } else {
                        partial_count += 1;
                    }
                }
            }
        }

        assert!(full_count > 400, "expected solid glyph cores, got {full_count}");
        assert!(partial_count > 50, "expected antialiased edge pixels, got {partial_count}");
        assert!(min_x >= 1 && max_x < WIDTH - 1);
        assert!(min_y >= 1 && max_y < HEIGHT - 1);
        assert_eq!(bounds.min_x, min_x);
        assert_eq!(bounds.max_x, max_x);
        assert_eq!(bounds.center_y, (min_y + max_y) / 2);
        let center_x = (min_x + max_x) as f32 * 0.5;
        let center_y = (min_y + max_y) as f32 * 0.5;
        assert!((center_x - WIDTH as f32 * 0.5).abs() < 4.0);
        assert!((center_y - HEIGHT as f32 * 0.5).abs() < 4.0);
    }

    #[test]
    fn long_phrase_scales_to_fit_width() {
        let rasterizer = TextRasterizer::new();
        let mut coverage = vec![0.0f32; WIDTH * HEIGHT];
        let cov_arr: &mut [f32; WIDTH * HEIGHT] = coverage.as_mut_slice().try_into().unwrap();
        rasterizer.rasterize_centered("SUPER LONG PHRASE THAT MUST FIT ON MATRIX", cov_arr);

        let mut min_x = WIDTH;
        let mut max_x = 0;
        for y in 0..HEIGHT {
            for x in 0..WIDTH {
                if cov_arr[y * WIDTH + x] > 0.0 {
                    min_x = min_x.min(x);
                    max_x = max_x.max(x);
                }
            }
        }

        assert!(min_x >= (HORIZ_MARGIN as usize) - 2);
        assert!(max_x <= WIDTH - (HORIZ_MARGIN as usize) + 2);
    }
}
