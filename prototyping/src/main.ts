import { HEIGHT, WIDTH, type Animation, type Running } from "./animation";

// Every file in ./animations default-exports an Animation; drop a new file in to add one.
const modules = import.meta.glob<{ default: Animation }>("./animations/*.ts", { eager: true });
const animations = Object.values(modules)
  .map((m) => m.default)
  .sort((a, b) => a.name.localeCompare(b.name));

const canvas = document.querySelector<HTMLCanvasElement>("#panel")!;
const picker = document.querySelector<HTMLSelectElement>("#picker")!;
const fpsLabel = document.querySelector<HTMLSpanElement>("#fps")!;
const ctx = canvas.getContext("2d")!;

// Integer scaling keeps every LED pixel the same size.
const main = canvas.parentElement!;
function fit() {
  const scale = Math.max(1, Math.floor(Math.min(main.clientWidth / WIDTH, main.clientHeight / HEIGHT)));
  canvas.style.width = `${WIDTH * scale}px`;
  canvas.style.height = `${HEIGHT * scale}px`;
}
new ResizeObserver(fit).observe(main);

for (const [i, a] of animations.entries()) picker.add(new Option(a.name, String(i)));

let running: Running | undefined;
let start = 0;
let last = 0;
let frame = 0;

function select(index: number) {
  const n = animations.length;
  index = ((index % n) + n) % n;
  running?.dispose?.();
  ctx.reset();
  ctx.fillStyle = "#000";
  ctx.fillRect(0, 0, WIDTH, HEIGHT);
  running = animations[index].create(ctx);
  picker.value = String(index);
  history.replaceState(null, "", `#${encodeURIComponent(animations[index].name)}`);
  start = last = performance.now();
  frame = 0;
}

let fpsFrames = 0;
let fpsSince = performance.now();
function tick(now: number) {
  requestAnimationFrame(tick);
  if (!running) return;
  running.render({ t: (now - start) / 1000, dt: (now - last) / 1000, frame: frame++ });
  last = now;

  fpsFrames++;
  if (now - fpsSince >= 500) {
    fpsLabel.textContent = `${Math.round((fpsFrames * 1000) / (now - fpsSince))} fps`;
    fpsFrames = 0;
    fpsSince = now;
  }
}

picker.addEventListener("change", () => select(Number(picker.value)));
document.querySelector("#prev")!.addEventListener("click", () => select(Number(picker.value) - 1));
document.querySelector("#next")!.addEventListener("click", () => select(Number(picker.value) + 1));
window.addEventListener("keydown", (e) => {
  if (e.key === "ArrowLeft") select(Number(picker.value) - 1);
  if (e.key === "ArrowRight") select(Number(picker.value) + 1);
});

const fromHash = decodeURIComponent(location.hash.slice(1));
select(Math.max(0, animations.findIndex((a) => a.name === fromHash)));
requestAnimationFrame(tick);
