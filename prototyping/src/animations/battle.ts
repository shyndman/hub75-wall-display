import { HEIGHT, WIDTH, type Animation } from "../animation";
import { loadMap } from "../battle/load";
import { World } from "../battle/world";

const battle: Animation = {
  name: "Battle",
  create(ctx) {
    const image = ctx.createImageData(WIDTH, HEIGHT);
    const out = new Uint32Array(image.data.buffer);
    let world: World | null = null;
    let disposed = false;
    loadMap("snow").then((data) => {
      if (disposed) return;
      world = new World(data);
      // ?ff=30 skips 30 simulated seconds ahead, for inspecting later moments.
      const ff = Number(new URLSearchParams(location.search).get("ff") ?? 0);
      for (let t = 0; t < ff; t += 1 / 60) world.update(1 / 60);
      if (ff) document.title = world.summary();
    });
    return {
      render({ dt }) {
        if (!world) return;
        world.update(Math.min(dt, 0.05));
        world.render(out);
        ctx.putImageData(image, 0, 0);
      },
      dispose() {
        disposed = true;
      },
    };
  },
};

export default battle;
