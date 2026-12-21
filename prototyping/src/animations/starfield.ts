import { HEIGHT, WIDTH, type Animation } from "../animation";

// Horizontal parallax starfield — suits the wide panel.
const starfield: Animation = {
  name: "Starfield",
  create(ctx) {
    const stars = Array.from({ length: 300 }, () => ({
      x: Math.random() * WIDTH,
      y: Math.floor(Math.random() * HEIGHT),
      z: Math.random(),
    }));
    return {
      render({ dt }) {
        ctx.fillStyle = "rgba(0, 0, 0, 0.35)";
        ctx.fillRect(0, 0, WIDTH, HEIGHT);
        for (const s of stars) {
          s.x -= (20 + s.z * 220) * dt;
          if (s.x < 0) {
            s.x += WIDTH;
            s.y = Math.floor(Math.random() * HEIGHT);
          }
          const b = Math.round(80 + s.z * 175);
          ctx.fillStyle = `rgb(${b}, ${b}, ${Math.min(255, b + 40)})`;
          ctx.fillRect(Math.floor(s.x), s.y, 1, 1);
        }
      },
    };
  },
};

export default starfield;
