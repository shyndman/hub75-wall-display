import { HEIGHT, WIDTH, type Animation } from "../animation";

const TEXT = "HELLO FROM A 512×64 PANEL  ✦  ";

const scroller: Animation = {
  name: "Scroller",
  create(ctx) {
    ctx.font = "bold 48px monospace";
    ctx.textBaseline = "middle";
    ctx.imageSmoothingEnabled = false;
    const span = ctx.measureText(TEXT).width;
    return {
      render({ t }) {
        ctx.fillStyle = "#000";
        ctx.fillRect(0, 0, WIDTH, HEIGHT);
        const offset = -((t * 120) % span);
        for (let x = offset; x < WIDTH; x += span) {
          const g = ctx.createLinearGradient(x, 0, x + span, 0);
          g.addColorStop(0, `hsl(${(t * 60) % 360} 100% 60%)`);
          g.addColorStop(1, `hsl(${(t * 60 + 180) % 360} 100% 60%)`);
          ctx.fillStyle = g;
          ctx.fillText(TEXT, Math.round(x), HEIGHT / 2 + 2);
        }
      },
    };
  },
};

export default scroller;
