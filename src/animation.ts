export const WIDTH = 512;
export const HEIGHT = 64;

export interface FrameInfo {
  /** Seconds since this animation started. */
  t: number;
  /** Seconds since the previous frame. */
  dt: number;
  /** Frames rendered since this animation started. */
  frame: number;
}

/** Per-run state lives in the closure returned by `create`. */
export interface Running {
  render(info: FrameInfo): void;
  dispose?(): void;
}

export interface Animation {
  /** Shown in the picker and used in the URL hash. */
  name: string;
  create(ctx: CanvasRenderingContext2D): Running;
}

/**
 * Helper for per-pixel animations: hands you a 512x64 RGBA buffer
 * and blits it to the canvas after your callback returns.
 */
export function pixelAnimation(
  name: string,
  draw: (px: Uint8ClampedArray, info: FrameInfo) => void,
): Animation {
  return {
    name,
    create(ctx) {
      const image = ctx.createImageData(WIDTH, HEIGHT);
      return {
        render(info) {
          draw(image.data, info);
          ctx.putImageData(image, 0, 0);
        },
      };
    },
  };
}
