import { HEIGHT, WIDTH, pixelAnimation } from "../animation";

export default pixelAnimation("Plasma", (px, { t }) => {
  let i = 0;
  for (let y = 0; y < HEIGHT; y++) {
    for (let x = 0; x < WIDTH; x++) {
      const v =
        Math.sin(x / 23 + t) +
        Math.sin((y / 9 + t) * 0.7) +
        Math.sin((x + y) / 31 + t * 1.3) +
        Math.sin(Math.hypot(x - 256 - Math.sin(t / 2) * 200, y - 32) / 12);
      px[i++] = 128 + 127 * Math.sin(v * Math.PI);
      px[i++] = 128 + 127 * Math.sin(v * Math.PI + 2.1);
      px[i++] = 128 + 127 * Math.sin(v * Math.PI + 4.2);
      px[i++] = 255;
    }
  }
});
