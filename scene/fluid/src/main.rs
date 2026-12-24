//! Standalone 512×64 fluid Scene with QOI encoding, rigid text obstacles, local preview, and TCP streaming.
//!
//! Runs the SIMD fluid solver at 30 fps (two 60 Hz steps per frame), primes each
//! centered Roboto Bold phrase with centerline puffs 600 ms ahead, renders
//! antialiased rigid text barriers that push fluid outward on appear and alternate
//! between `ExitEffect::Pull` and `ExitEffect::Release` on exit, and encodes each
//! RGB888 frame to QOI via `rapid-qoi` into a preallocated framed buffer.
//!
//! Usage:
//! - `cargo run --release` — 512×64 local preview window at 30 fps (Esc or close to quit)
//! - `cargo run --release -- --target <host[:port]>` — stream headless to ESP over TCP
//! - `cargo run --release -- --target <host[:port]> --preview` — stream + local window
//! - `cargo run --release -- --bench [frames] [--seed <u64>]` — headless throughput run

mod net;
mod obstacle;
mod puff;
mod sim;
mod text;

use std::num::NonZeroU32;
use std::rc::Rc;
use std::time::{Duration, Instant};

use net::{FRAME_HEADER_BYTES, FrameSender, parse_target_addr, write_frame_header};
use rapid_qoi::{Colors, Qoi};
use sim::{ExitEffect, FluidSim, HEIGHT, RGB_LEN, STEPS_PER_FRAME, WIDTH};
use softbuffer::{Context, Surface};
use text::{TextMask, TextRasterizer};
use winit::application::ApplicationHandler;
use winit::dpi::PhysicalSize;
use winit::event::{ElementState, KeyEvent, WindowEvent};
use winit::event_loop::{ActiveEventLoop, ControlFlow, EventLoop};
use winit::keyboard::{Key, NamedKey};
use winit::window::{Window, WindowId};

const TARGET_FPS: u64 = 30;
const FRAME_INTERVAL: Duration = Duration::from_nanos(1_000_000_000 / TARGET_FPS);
const STAT_LOG_INTERVAL: Duration = Duration::from_secs(1);
const DEFAULT_BENCH_FRAMES: usize = 600;
const DEFAULT_BENCH_SEED: u64 = 0x5EED_F101_D000_0001;

const QOI_DESC: Qoi = Qoi {
    width: WIDTH as u32,
    height: HEIGHT as u32,
    colors: Colors::Rgb,
};

struct CliArgs {
    bench_frames: Option<usize>,
    seed: Option<u64>,
    target: Option<String>,
    preview: bool,
}

fn main() {
    let args = parse_args();

    if let Some(frames) = args.bench_frames {
        run_bench(frames, args.seed.unwrap_or(DEFAULT_BENCH_SEED));
        return;
    }

    let seed = args.seed.unwrap_or_else(|| fastrand::u64(..));
    if !args.preview
        && let Some(target_addr) = args.target
    {
        run_headless_stream(seed, target_addr);
        return;
    }

    let sender = args.target.map(FrameSender::new);
    let event_loop = EventLoop::new().expect("create event loop");
    let mut app = WindowApp::new(seed, sender);
    event_loop.run_app(&mut app).expect("run event loop");
}

fn parse_args() -> CliArgs {
    let mut args = std::env::args().skip(1).peekable();
    let mut bench_frames = None;
    let mut seed = None;
    let mut target = None;
    let mut preview = false;

    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--bench" => {
                let n = match args.peek().and_then(|s| s.parse::<usize>().ok()) {
                    Some(n) => {
                        args.next();
                        n
                    }
                    None => DEFAULT_BENCH_FRAMES,
                };
                bench_frames = Some(n);
            }
            "--seed" => {
                let val = args
                    .next()
                    .expect("--seed requires a u64 argument")
                    .parse::<u64>()
                    .expect("--seed must be a valid u64");
                seed = Some(val);
            }
            "--target" => {
                let raw = args
                    .next()
                    .expect("--target requires a <host[:port]> argument");
                let normalized = parse_target_addr(&raw).unwrap_or_else(|e| panic!("{e}"));
                target = Some(normalized);
            }
            "--preview" => {
                preview = true;
            }
            other => {
                panic!(
                    "unknown argument: {other}\n\
                     usage: fluid [--target <host[:port]>] [--preview] [--bench [frames]] [--seed <u64>]"
                )
            }
        }
    }

    CliArgs {
        bench_frames,
        seed,
        target,
        preview,
    }
}

fn run_bench(frames: usize, seed: u64) {
    assert!(frames > 0, "--bench frame count must be greater than 0");

    let mut pipe = FramePipeline::new(seed);
    let mut stats = StatsAccumulator::default();

    let wall_start = Instant::now();
    for _ in 0..frames {
        stats.record(&pipe.produce_frame(true), Duration::ZERO);
    }
    let wall = wall_start.elapsed();
    let f = stats.frames as f64;
    let fps = f / wall.as_secs_f64();
    let avg_bytes = stats.bytes_total as f64 / f;

    println!(
        "bench: {frames} frames (seed={seed}) in {:.2} ms ({fps:.1} fps max)",
        wall.as_secs_f64() * 1000.0
    );
    println!(
        "  avg: sim={:.1} us, qoi_enc={:.1} us, qoi_dec={:.1} us, total={:.1} us",
        stats.sim.as_secs_f64() * 1e6 / f,
        stats.qoi_enc.as_secs_f64() * 1e6 / f,
        stats.qoi_dec.as_secs_f64() * 1e6 / f,
        (stats.sim + stats.qoi_enc + stats.qoi_dec).as_secs_f64() * 1e6 / f,
    );
    println!(
        "  qoi: avg={:.1} KB, min={:.1} KB, max={:.1} KB (raw={:.1} KB, ratio={:.2}x)",
        avg_bytes / 1024.0,
        stats.bytes_min as f64 / 1024.0,
        stats.bytes_max as f64 / 1024.0,
        RGB_LEN as f64 / 1024.0,
        RGB_LEN as f64 / avg_bytes,
    );
}

fn run_headless_stream(seed: u64, target: String) {
    let mut pipe = FramePipeline::new(seed);
    let mut sender = FrameSender::new(target);
    let mut next_frame = Instant::now();
    let mut stat_start = Instant::now();
    let mut stats = StatsAccumulator::default();

    loop {
        if !sender.ensure_connected() {
            let now = Instant::now();
            if sender.next_retry() > now {
                std::thread::sleep(sender.next_retry() - now);
            }
            next_frame = Instant::now();
            stat_start = next_frame;
            stats = StatsAccumulator::default();
            continue;
        }

        let metrics = pipe.produce_frame(false);
        let t_tx = Instant::now();
        let sent = sender.send_frame(pipe.framed_bytes(metrics.qoi_bytes));
        let tx = t_tx.elapsed();

        if sent {
            stats.record(&metrics, tx);
            stats.maybe_log(&mut stat_start, false, true);
        }

        next_frame += FRAME_INTERVAL;
        let now = Instant::now();
        if next_frame > now {
            std::thread::sleep(next_frame - now);
        } else {
            next_frame = now;
        }
    }
}

struct WindowApp {
    pipe: FramePipeline,
    sender: Option<FrameSender>,
    window: Option<Rc<Window>>,
    surface: Option<Surface<Rc<Window>, Rc<Window>>>,
    next_frame: Instant,
    frame_due: bool,
    stat_start: Instant,
    stats: StatsAccumulator,
}

impl WindowApp {
    fn new(seed: u64, sender: Option<FrameSender>) -> Self {
        let now = Instant::now();
        Self {
            pipe: FramePipeline::new(seed),
            sender,
            window: None,
            surface: None,
            next_frame: now,
            frame_due: true,
            stat_start: now,
            stats: StatsAccumulator::default(),
        }
    }

    fn present_buffer(&mut self) {
        if let Some(surface) = self.surface.as_mut() {
            let mut buffer = surface.buffer_mut().expect("fetch softbuffer surface");
            let (pixels, _) = self.pipe.rgb_out.as_chunks::<3>();
            for (dst, rgb) in buffer.iter_mut().zip(pixels) {
                *dst = ((rgb[0] as u32) << 16) | ((rgb[1] as u32) << 8) | (rgb[2] as u32);
            }
            buffer.present().expect("present softbuffer frame");
        }
    }

    fn on_redraw(&mut self) {
        if self.frame_due {
            self.frame_due = false;
            let metrics = self.pipe.produce_frame(true);
            let tx = if let Some(sender) = self.sender.as_mut() {
                let t0 = Instant::now();
                sender.send_frame(self.pipe.framed_bytes(metrics.qoi_bytes));
                t0.elapsed()
            } else {
                Duration::ZERO
            };
            self.stats.record(&metrics, tx);
            self.stats
                .maybe_log(&mut self.stat_start, true, self.sender.is_some());
        }
        self.present_buffer();
    }
}

impl ApplicationHandler for WindowApp {
    fn resumed(&mut self, event_loop: &ActiveEventLoop) {
        if self.window.is_some() {
            return;
        }
        let attrs = Window::default_attributes()
            .with_title("Fluid Scene (512x64 @ 30fps QOI)")
            .with_inner_size(PhysicalSize::new(WIDTH as u32, HEIGHT as u32))
            .with_resizable(false);
        let window = Rc::new(event_loop.create_window(attrs).expect("create window"));
        let context = Context::new(window.clone()).expect("create softbuffer context");
        let mut surface =
            Surface::new(&context, window.clone()).expect("create softbuffer surface");
        surface
            .resize(
                NonZeroU32::new(WIDTH as u32).unwrap(),
                NonZeroU32::new(HEIGHT as u32).unwrap(),
            )
            .expect("resize softbuffer surface");
        self.window = Some(window);
        self.surface = Some(surface);
        self.next_frame = Instant::now();
    }

    fn window_event(&mut self, event_loop: &ActiveEventLoop, _id: WindowId, event: WindowEvent) {
        match event {
            WindowEvent::CloseRequested => event_loop.exit(),
            WindowEvent::KeyboardInput {
                event:
                    KeyEvent {
                        logical_key: Key::Named(NamedKey::Escape),
                        state: ElementState::Pressed,
                        ..
                    },
                ..
            } => event_loop.exit(),
            WindowEvent::RedrawRequested => self.on_redraw(),
            _ => {}
        }
    }

    fn about_to_wait(&mut self, event_loop: &ActiveEventLoop) {
        let now = Instant::now();
        if now >= self.next_frame {
            self.frame_due = true;
            if let Some(window) = self.window.as_ref() {
                window.request_redraw();
            }
            self.next_frame += FRAME_INTERVAL;
            if self.next_frame < now {
                self.next_frame = now + FRAME_INTERVAL;
            }
        }
        event_loop.set_control_flow(ControlFlow::WaitUntil(self.next_frame));
    }
}

struct FramePipeline {
    sim: FluidSim,
    phrases: PhraseScheduler,
    rgb_in: Vec<u8>,
    frame_buf: Vec<u8>,
    rgb_out: Vec<u8>,
}

struct FrameMetrics {
    sim: Duration,
    qoi_enc: Duration,
    qoi_dec: Duration,
    qoi_bytes: usize,
}

impl FramePipeline {
    fn new(seed: u64) -> Self {
        Self {
            sim: FluidSim::new(seed),
            phrases: PhraseScheduler::new(seed),
            rgb_in: vec![0u8; RGB_LEN],
            frame_buf: vec![0u8; FRAME_HEADER_BYTES + QOI_DESC.encoded_size_limit()],
            rgb_out: vec![0u8; RGB_LEN],
        }
    }

    fn produce_frame(&mut self, decode_rgb: bool) -> FrameMetrics {
        let t0 = Instant::now();
        self.phrases.tick(&mut self.sim);
        for _ in 0..STEPS_PER_FRAME {
            self.sim.step();
        }
        self.sim.render_rgb(&mut self.rgb_in);
        let t1 = Instant::now();

        let qoi_bytes = QOI_DESC
            .encode(&self.rgb_in, &mut self.frame_buf[FRAME_HEADER_BYTES..])
            .expect("preallocated QOI buffer is large enough");
        write_frame_header(&mut self.frame_buf, qoi_bytes);
        let t2 = Instant::now();

        let qoi_dec = if decode_rgb {
            Qoi::decode(
                &self.frame_buf[FRAME_HEADER_BYTES..FRAME_HEADER_BYTES + qoi_bytes],
                &mut self.rgb_out,
            )
            .expect("encoded QOI frame decodes cleanly");
            t2.elapsed()
        } else {
            Duration::ZERO
        };

        FrameMetrics {
            sim: t1 - t0,
            qoi_enc: t2 - t1,
            qoi_dec,
            qoi_bytes,
        }
    }

    fn framed_bytes(&self, qoi_bytes: usize) -> &[u8] {
        &self.frame_buf[..FRAME_HEADER_BYTES + qoi_bytes]
    }
}

const TEST_PHRASES: &[&str] = &["Washer's Done!", "Backdoor Open!"];
const INITIAL_DELAY_FRAMES: u64 = 3 * TARGET_FPS;
const PRIME_LEAD_FRAMES: u64 = (TARGET_FPS * 600) / 1000; // 600 ms before text appears
const PRIME_PUFF_SPACING: usize = 70;
const PRIME_PUFF_Y_JITTER: isize = 18;
const PHRASE_HOLD_FRAMES: u64 = 5 * TARGET_FPS;
const PHRASE_GAP_FRAMES: u64 = 10 * TARGET_FPS;

enum PhraseState {
    Waiting { frames_left: u64 },
    Priming { phrase: &'static str, frames_left: u64 },
    Holding { frames_left: u64 },
}

struct PhraseScheduler {
    rasterizer: TextRasterizer,
    mask: TextMask,
    next_phrase: usize,
    next_exit: ExitEffect,
    rng: fastrand::Rng,
    state: PhraseState,
}

impl PhraseScheduler {
    fn new(seed: u64) -> Self {
        Self {
            rasterizer: TextRasterizer::new(),
            mask: TextMask::new(),
            next_phrase: 0,
            next_exit: ExitEffect::Pull,
            rng: fastrand::Rng::with_seed(seed ^ 0x9e37_79b9_7f4a_7c15),
            state: PhraseState::Waiting {
                frames_left: INITIAL_DELAY_FRAMES,
            },
        }
    }

    /// Advances the phrase timer by one output frame, priming the phrase's
    /// centerline with discrete puffs 600 ms before installing its rigid obstacle.
    fn tick(&mut self, sim: &mut FluidSim) {
        let expired = match &mut self.state {
            PhraseState::Waiting { frames_left }
            | PhraseState::Priming { frames_left, .. }
            | PhraseState::Holding { frames_left } => {
                *frames_left -= 1;
                *frames_left == 0
            }
        };
        if !expired {
            return;
        }

        match self.state {
            PhraseState::Holding { .. } => {
                let exit = self.next_exit;
                let (next_exit, label) = match exit {
                    ExitEffect::Pull => (ExitEffect::Release, "pulling fluid inward"),
                    ExitEffect::Release => (ExitEffect::Pull, "releasing solidness"),
                };
                self.next_exit = next_exit;
                println!("obstacle: clearing phrase ({label})");
                sim.clear_obstacle(exit);
                self.state = PhraseState::Waiting {
                    frames_left: PHRASE_GAP_FRAMES - PRIME_LEAD_FRAMES,
                };
            }
            PhraseState::Waiting { .. } => {
                let phrase = TEST_PHRASES[self.next_phrase];
                self.next_phrase = (self.next_phrase + 1) % TEST_PHRASES.len();
                self.prime_phrase(phrase, sim);
                self.state = PhraseState::Priming { phrase, frames_left: PRIME_LEAD_FRAMES };
            }
            PhraseState::Priming { phrase, .. } => {
                let normals_source = if self.mask.normals().is_some() {
                    "precomputed curve normals"
                } else {
                    "coverage-gradient fallback"
                };
                println!(
                    "obstacle: showing phrase \"{phrase}\" (pushing fluid outward via {normals_source})"
                );
                sim.set_obstacle_mask(&self.mask);
                self.state = PhraseState::Holding { frames_left: PHRASE_HOLD_FRAMES };
            }
        }
    }

    /// Rasterizes `phrase` into `self.mask` and emits vertically jittered priming
    /// puffs along its horizontal centerline so ink is present before the obstacle appears.
    fn prime_phrase(&mut self, phrase: &str, sim: &mut FluidSim) {
        if let Some(bounds) = self.rasterizer.rasterize_centered(phrase, &mut self.mask) {
            let xs = bounds.centerline_xs(PRIME_PUFF_SPACING);
            for &x in &xs {
                let dy = self.rng.isize(-PRIME_PUFF_Y_JITTER..=PRIME_PUFF_Y_JITTER);
                let y = (bounds.center_y as isize + dy).clamp(0, (HEIGHT - 1) as isize) as usize;
                sim.add_puff_at(x, y);
            }
            println!("obstacle: priming \"{phrase}\" with {} centerline puffs", xs.len());
        }
    }
}

struct StatsAccumulator {
    frames: usize,
    sim: Duration,
    qoi_enc: Duration,
    qoi_dec: Duration,
    tx: Duration,
    bytes_total: usize,
    bytes_min: usize,
    bytes_max: usize,
}

impl Default for StatsAccumulator {
    fn default() -> Self {
        Self {
            frames: 0,
            sim: Duration::ZERO,
            qoi_enc: Duration::ZERO,
            qoi_dec: Duration::ZERO,
            tx: Duration::ZERO,
            bytes_total: 0,
            bytes_min: usize::MAX,
            bytes_max: 0,
        }
    }
}

impl StatsAccumulator {
    fn record(&mut self, m: &FrameMetrics, tx: Duration) {
        self.frames += 1;
        self.sim += m.sim;
        self.qoi_enc += m.qoi_enc;
        self.qoi_dec += m.qoi_dec;
        self.tx += tx;
        self.bytes_total += m.qoi_bytes;
        self.bytes_min = self.bytes_min.min(m.qoi_bytes);
        self.bytes_max = self.bytes_max.max(m.qoi_bytes);
    }

    fn maybe_log(&mut self, start: &mut Instant, show_dec: bool, show_tx: bool) {
        let elapsed = start.elapsed();
        if elapsed < STAT_LOG_INTERVAL {
            return;
        }
        let f = self.frames as f64;
        print!(
            "{:.1} fps | sim={:.0} us | qoi_enc={:.0} us",
            f / elapsed.as_secs_f64(),
            self.sim.as_secs_f64() * 1e6 / f,
            self.qoi_enc.as_secs_f64() * 1e6 / f,
        );
        if show_dec {
            print!(" | qoi_dec={:.0} us", self.qoi_dec.as_secs_f64() * 1e6 / f);
        }
        if show_tx {
            print!(" | tx={:.0} us", self.tx.as_secs_f64() * 1e6 / f);
        }
        println!(" | qoi={:.1} KB", (self.bytes_total as f64 / f) / 1024.0);
        *start = Instant::now();
        *self = Self::default();
    }
}
