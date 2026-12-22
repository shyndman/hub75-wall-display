//! Standalone 512×64 fluid Scene with QOI round-trip validation and benchmarking.
//!
//! Runs the SIMD fluid solver at 30 fps (two 60 Hz steps per frame), encodes
//! each RGB888 frame to QOI via `rapid-qoi` into a preallocated buffer, decodes
//! it back, and either presents it in a bare 1:1 native window (`winit` +
//! `softbuffer`) or benchmarks peak headless throughput with `--bench [frames]`.
//!
//! Usage:
//! - `cargo run --release` — 512×64 window at 30 fps (Esc or close to quit)
//! - `cargo run --release -- --bench [frames] [--seed <u64>]` — headless throughput run

mod sim;

use std::num::NonZeroU32;
use std::rc::Rc;
use std::time::{Duration, Instant};

use rapid_qoi::{Colors, Qoi};
use sim::{FluidSim, HEIGHT, RGB_LEN, STEPS_PER_FRAME, WIDTH};
use softbuffer::{Context, Surface};
use winit::application::ApplicationHandler;
use winit::dpi::PhysicalSize;
use winit::event::{ElementState, KeyEvent, WindowEvent};
use winit::event_loop::{ActiveEventLoop, ControlFlow, EventLoop};
use winit::keyboard::{Key, NamedKey};
use winit::window::{Window, WindowId};

const TARGET_FPS: u64 = 30;
const FRAME_INTERVAL: Duration = Duration::from_nanos(1_000_000_000 / TARGET_FPS);
const DEFAULT_BENCH_FRAMES: usize = 600;
const DEFAULT_BENCH_SEED: u64 = 0x5EED_F101_D000_0001;

const QOI_DESC: Qoi = Qoi {
    width: WIDTH as u32,
    height: HEIGHT as u32,
    colors: Colors::Rgb,
};

fn main() {
    let mut args = std::env::args().skip(1).peekable();
    let mut bench_frames = None;
    let mut seed = None;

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
            other => {
                panic!("unknown argument: {other}\nusage: fluid [--bench [frames]] [--seed <u64>]")
            }
        }
    }

    if let Some(frames) = bench_frames {
        run_bench(frames, seed.unwrap_or(DEFAULT_BENCH_SEED));
        return;
    }

    let seed = seed.unwrap_or_else(|| fastrand::u64(..));
    let event_loop = EventLoop::new().expect("create event loop");
    let mut app = WindowApp::new(seed);
    event_loop.run_app(&mut app).expect("run event loop");
}

fn run_bench(frames: usize, seed: u64) {
    assert!(frames > 0, "--bench frame count must be greater than 0");

    let mut pipe = FramePipeline::new(seed);
    let mut stats = StatsAccumulator::default();

    let wall_start = Instant::now();
    for _ in 0..frames {
        stats.record(&pipe.produce_frame());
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

struct WindowApp {
    pipe: FramePipeline,
    window: Option<Rc<Window>>,
    surface: Option<Surface<Rc<Window>, Rc<Window>>>,
    next_frame: Instant,
    frame_due: bool,
    stat_start: Instant,
    stats: StatsAccumulator,
}

impl WindowApp {
    fn new(seed: u64) -> Self {
        let now = Instant::now();
        Self {
            pipe: FramePipeline::new(seed),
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
            self.stats.record(&self.pipe.produce_frame());

            let elapsed = self.stat_start.elapsed();
            if elapsed >= Duration::from_secs(1) {
                let f = self.stats.frames as f64;
                println!(
                    "{:.1} fps | sim={:.0} us | qoi_enc={:.0} us | qoi_dec={:.0} us | qoi={:.1} KB",
                    f / elapsed.as_secs_f64(),
                    self.stats.sim.as_secs_f64() * 1e6 / f,
                    self.stats.qoi_enc.as_secs_f64() * 1e6 / f,
                    self.stats.qoi_dec.as_secs_f64() * 1e6 / f,
                    (self.stats.bytes_total as f64 / f) / 1024.0,
                );
                self.stat_start = Instant::now();
                self.stats = StatsAccumulator::default();
            }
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
    rgb_in: Vec<u8>,
    qoi_buf: Vec<u8>,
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
            rgb_in: vec![0u8; RGB_LEN],
            qoi_buf: vec![0u8; QOI_DESC.encoded_size_limit()],
            rgb_out: vec![0u8; RGB_LEN],
        }
    }

    fn produce_frame(&mut self) -> FrameMetrics {
        let t0 = Instant::now();
        for _ in 0..STEPS_PER_FRAME {
            self.sim.step();
        }
        self.sim.render_rgb(&mut self.rgb_in);
        let t1 = Instant::now();

        let qoi_bytes = QOI_DESC
            .encode(&self.rgb_in, &mut self.qoi_buf)
            .expect("preallocated QOI buffer is large enough");
        let t2 = Instant::now();

        Qoi::decode(&self.qoi_buf[..qoi_bytes], &mut self.rgb_out)
            .expect("encoded QOI frame decodes cleanly");
        let t3 = Instant::now();

        FrameMetrics {
            sim: t1 - t0,
            qoi_enc: t2 - t1,
            qoi_dec: t3 - t2,
            qoi_bytes,
        }
    }
}

struct StatsAccumulator {
    frames: usize,
    sim: Duration,
    qoi_enc: Duration,
    qoi_dec: Duration,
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
            bytes_total: 0,
            bytes_min: usize::MAX,
            bytes_max: 0,
        }
    }
}

impl StatsAccumulator {
    fn record(&mut self, m: &FrameMetrics) {
        self.frames += 1;
        self.sim += m.sim;
        self.qoi_enc += m.qoi_enc;
        self.qoi_dec += m.qoi_dec;
        self.bytes_total += m.qoi_bytes;
        self.bytes_min = self.bytes_min.min(m.qoi_bytes);
        self.bytes_max = self.bytes_max.max(m.qoi_bytes);
    }
}
