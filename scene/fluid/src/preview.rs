//! Local 512×64 desktop preview window for the fluid Scene.
//!
//! Renders decoded QOI frames at 30 fps through `winit` and `softbuffer`,
//! optionally forwarding the same framed TCP stream to the ESP32-P4 display.
//! Compiled only when the `preview` Cargo feature is enabled so container
//! builds omit X11/Wayland/windowing dependencies.

use std::num::NonZeroU32;
use std::rc::Rc;
use std::time::{Duration, Instant};

use softbuffer::{Context, Surface};
use winit::application::ApplicationHandler;
use winit::dpi::PhysicalSize;
use winit::event::{ElementState, KeyEvent, WindowEvent};
use winit::event_loop::{ActiveEventLoop, ControlFlow, EventLoop};
use winit::keyboard::{Key, NamedKey};
use winit::window::{Window, WindowId};

use crate::net::FrameSender;
use crate::sim::{HEIGHT, WIDTH};
use crate::{FRAME_INTERVAL, FramePipeline, StatsAccumulator};

/// Opens the 512×64 preview window and drives the 30 fps render loop until closed.
pub(crate) fn run(seed: u64, target: Option<String>) {
    println!(
        "starting fluid scene (preview, seed={seed}, target={})",
        target.as_deref().unwrap_or("none")
    );
    let sender = target.map(FrameSender::new);
    let event_loop = EventLoop::new().expect("create event loop");
    let mut app = WindowApp::new(seed, sender);
    event_loop.run_app(&mut app).expect("run event loop");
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
