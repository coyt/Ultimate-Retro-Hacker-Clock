# VFD2 clip format for the optional frame bridge

The optional PC bridge samples rendered frames from a browser and serves them in this format. The example dimensions below describe the clock's frame transport. The original doodle keeps the drawing dimensions declared in its sketch. See the [sketch integration notes](gallery-api.md) for the live ESP32 renderer.

## The request

```http
GET /v1/clip?seed=198533741 HTTP/1.1
Host: 192.168.1.25:8787
```

The seed is an unsigned decimal 32-bit number. Different panels and appearances request different seeds. Mapping a seed to an item in a collection makes retries cheap and reproducible. Serve one complete loop for one artwork. The ESP32 centers the clip and repeats the loop to fill the scheduled duration. It can prefetch a clip while it displays the clock.

## The response

Return **200**, **Content-Type: application/octet-stream** and **Content-Length** with the exact body size. The binary body starts with this 16-byte header. Multi-byte integers are unsigned and little-endian.

| Offset | Bytes | Meaning |
|---:|---:|---|
| 0 | 4 | ASCII `VFD2` |
| 4 | 2 | Width, 1–128 pixels |
| 6 | 2 | Height, 1–256 pixels |
| 8 | 2 | Frame count, 2–240 |
| 10 | 2 | Milliseconds per frame, 33–2000 |
| 12 | 4 | Bytes following the header, at most 2 MiB |

Write the frames consecutively, top row first. Each byte holds eight horizontal pixels, **leftmost in bit 7**. A set bit lights a pixel. End every row on a byte boundary, with any unused low bits zero. The payload size must equal `ceil(width / 8) × height × frames`. Keep the aspect ratio of a square doodle by returning a square clip. A **128 × 128** loop of **64 frames at 8 fps** lasts eight seconds and transfers 131,088 bytes including its header.

Serve the bytes directly with identity encoding and an ordinary public HTTPS certificate. The firmware uses a certificate trust bundle and synchronizes its clock before HTTPS. A temporary **503** means no clip is available yet. Each panel keeps its last successful clip in RAM while the feed is unavailable. The master never needs the frame data.

## Getting a first response online

The supplied `gallery-example.vfd` is an original 64 × 64 wire-format test animation, 16 frames at 125 ms. Its exact length is 8,208 bytes. It can be served for every seed while the artwork exporter is being connected.

The site can render selected doodles to animated GIF or WebP once per catalog update. Run the project's converter on the resulting animation to produce a wire-format clip.

```sh
python -m pip install Pillow
python tools/gallery_import.py doodle.gif --fps 8 --frames 64 --output doodle.vfd
```

Pre-rendering a small rotating collection lets an ordinary static file server carry the image data. Here is an example route for a site using a Fetch-style edge worker with a static asset binding. Publish the sample as `/vfd-clips/sample.vfd`, then add exported artworks to the list.

```js
const clips = ["/vfd-clips/sample.vfd"];

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname !== "/v1/clip") return env.ASSETS.fetch(request);
    if (request.method !== "GET") return new Response(null, { status: 405 });
    const seed = url.searchParams.get("seed");
    if (!/^\d{1,10}$/.test(seed ?? "") || Number(seed) > 0xffffffff)
      return new Response("Invalid seed", { status: 400 });

    const path = clips[Number(seed) % clips.length];
    const asset = await env.ASSETS.fetch(new URL(path, url.origin).href);
    if (!asset.ok) return new Response(null, { status: 503 });
    const bytes = await asset.arrayBuffer();
    return new Response(bytes, { headers: {
      "Content-Type": "application/octet-stream",
      "Content-Length": String(bytes.byteLength),
      "Cache-Control": "public, max-age=300, no-transform"
    }});
  }
};
```

The expected first 16 bytes of the supplied test clip are `56 46 44 32 40 00 40 00 10 00 7d 00 00 20 00 00`. Return the same header layout with each artwork's own dimensions and frame count. Once the route is live, enabling Gallery on any digit will let that display fetch it directly. The master can change the origin for all six panels if the artist hosts the API on a subdomain.
