declare module "jpeg-js" {
  export interface JpegDecodeOptions {
    useTArray?: boolean;
    formatAsRGBA?: boolean;
    maxResolutionInMP?: number;
    maxMemoryUsageInMB?: number;
  }
  export interface JpegImageData {
    width: number;
    height: number;
    data: Uint8Array;
  }
  export function decode(buffer: Uint8Array | ArrayLike<number>, options?: JpegDecodeOptions): JpegImageData;
}
