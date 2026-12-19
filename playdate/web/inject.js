// Builds a complete VVVVVV.pdx from the game's data.zip and this port's data-free base bundle, in the browser or in Node; no dependencies.

const TRACK_NAMES = ["0levelcomplete", "1pushingonwards", "2positiveforce", "3potentialforanything", "4passionforexploring", "5intermission",
    "6presentingvvvvvv", "7gamecomplete", "8predestinedfate", "9positiveforcereversed", "10popularpotpourri", "11pipedream", "12pressurecooker",
    "13pacedenergy", "14piercingthesky", "predestinedfatefinallevel"];
const BLOBS = {music: "vvvvvvmusic.vvv", mmmmmm: "mmmmmm.vvv"};
const MUSIC_RATE = 22050, SOUND_RATE = 44100, BLOCK = 1024, TOWER_BG_GRAY = 62;
const text = new TextDecoder();

const u16 = (b, o) => b[o] | b[o + 1] << 8;
const u32 = (b, o) => (b[o] | b[o + 1] << 8 | b[o + 2] << 16 | b[o + 3] << 24) >>> 0;
const be32 = (b, o) => (b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3]) >>> 0;

const CRC = new Uint32Array(256).map((_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ c >>> 1 : c >>> 1; return c >>> 0; });
export function crc32(bytes, crc = 0) {
    crc = ~crc;
    for (let i = 0; i < bytes.length; i++) crc = CRC[(crc ^ bytes[i]) & 255] ^ crc >>> 8;
    return ~crc >>> 0;
}

function adler32(bytes) {
    let a = 1, b = 0;
    for (let i = 0; i < bytes.length;) {
        const end = Math.min(i + 3800, bytes.length);
        for (; i < end; i++) { a += bytes[i]; b += a; }
        a %= 65521; b %= 65521;
    }
    return (b << 16 | a) >>> 0;
}

async function pipe(bytes, stream) {
    return new Uint8Array(await new Response(new Blob([bytes]).stream().pipeThrough(stream)).arrayBuffer());
}
const inflateRaw = bytes => pipe(bytes, new DecompressionStream("deflate-raw"));
const inflateZlib = bytes => pipe(bytes, new DecompressionStream("deflate"));
const deflateRaw = bytes => pipe(bytes, new CompressionStream("deflate-raw"));
const deflateZlib = bytes => pipe(bytes, new CompressionStream("deflate"));

export function concat(parts) {
    const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
    let at = 0;
    for (const p of parts) { out.set(p, at); at += p.length; }
    return out;
}

export function unzip(zip) {
    let end = zip.length - 22;
    while (end >= 0 && u32(zip, end) !== 0x06054b50) end--;
    if (end < 0) throw new Error("not a zip file");
    const files = new Map();
    let at = u32(zip, end + 16);
    for (let n = u16(zip, end + 10); n > 0; n--) {
        if (u32(zip, at) !== 0x02014b50) throw new Error("damaged zip directory");
        const method = u16(zip, at + 10), packed = u32(zip, at + 20), size = u32(zip, at + 24), local = u32(zip, at + 42);
        const name = text.decode(zip.subarray(at + 46, at + 46 + u16(zip, at + 28)));
        at += 46 + u16(zip, at + 28) + u16(zip, at + 30) + u16(zip, at + 32);
        if (name.endsWith("/")) continue;
        files.set(name, async () => {
            const start = local + 30 + u16(zip, local + 26) + u16(zip, local + 28);
            const body = zip.subarray(start, start + packed);
            if (method === 0) return body;
            if (method !== 8) throw new Error(`${name}: unsupported zip compression ${method}`);
            const out = await inflateRaw(body);
            if (out.length !== size) throw new Error(`${name}: wrong size after unpacking`);
            return out;
        });
    }
    return files;
}

export async function zip(entries) {
    const parts = [], central = [];
    let offset = 0;
    for (const [name, bytes] of entries) {
        const label = new TextEncoder().encode(name);
        let body = bytes, method = 0;
        if (!name.endsWith(".pda")) {
            const packed = await deflateRaw(bytes);
            if (packed.length < bytes.length) { body = packed; method = 8; }
        }
        const head = new Uint8Array(30 + label.length), view = new DataView(head.buffer);
        view.setUint32(0, 0x04034b50, true); view.setUint16(4, 20, true); view.setUint16(6, 0x800, true); view.setUint16(8, method, true);
        view.setUint16(12, 0x21, true); view.setUint32(14, crc32(bytes), true); view.setUint32(18, body.length, true);
        view.setUint32(22, bytes.length, true); view.setUint16(26, label.length, true);
        head.set(label, 30);
        const dir = new Uint8Array(46 + label.length), dv = new DataView(dir.buffer);
        dv.setUint32(0, 0x02014b50, true); dv.setUint16(4, 20, true); dir.set(head.subarray(4, 30), 6); dv.setUint32(42, offset, true);
        dir.set(label, 46);
        parts.push(head, body); central.push(dir);
        offset += head.length + body.length;
    }
    const dirSize = central.reduce((n, d) => n + d.length, 0), tail = new Uint8Array(22), tv = new DataView(tail.buffer);
    tv.setUint32(0, 0x06054b50, true); tv.setUint16(8, central.length, true); tv.setUint16(10, central.length, true);
    tv.setUint32(12, dirSize, true); tv.setUint32(16, offset, true);
    return new Blob([...parts, ...central, tail], {type: "application/zip"});
}

function pngChunks(png) {
    const chunks = [];
    for (let at = 8; at + 12 <= png.length;) {
        const size = be32(png, at);
        chunks.push([text.decode(png.subarray(at + 4, at + 8)), png.subarray(at + 8, at + 8 + size)]);
        at += 12 + size;
    }
    return chunks;
}

function pngBuild(chunks) {
    const parts = [new Uint8Array([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A])];
    for (const [kind, body] of chunks) {
        const part = new Uint8Array(12 + body.length), view = new DataView(part.buffer);
        view.setUint32(0, body.length);
        part.set(new TextEncoder().encode(kind), 4);
        part.set(body, 8);
        view.setUint32(8 + body.length, crc32(part.subarray(4, 8 + body.length)));
        parts.push(part);
    }
    return concat(parts);
}

function zlibStored(rows) {
    const parts = [new Uint8Array([0x78, 0x01])];
    for (let at = 0; at < rows.length || at === 0; at += 65535) {
        const n = Math.min(65535, rows.length - at), head = new Uint8Array(5);
        head[0] = at + n >= rows.length ? 1 : 0;
        head[1] = n & 255; head[2] = n >> 8; head[3] = ~n & 255; head[4] = ~n >> 8 & 255;
        parts.push(head, rows.subarray(at, at + n));
    }
    const sum = adler32(rows);
    parts.push(new Uint8Array([sum >>> 24, sum >> 16 & 255, sum >> 8 & 255, sum & 255]));
    return concat(parts);
}

function unfilter(raw, height, stride, bpp) {
    const out = new Uint8Array(raw.length);
    for (let y = 0; y < height; y++) {
        const base = y * (stride + 1), kind = raw[base], line = base + 1, prev = line - stride - 1;
        for (let i = 0; i < stride; i++) {
            const left = i >= bpp ? out[line + i - bpp] : 0, up = y ? out[prev + i] : 0, corner = y && i >= bpp ? out[prev + i - bpp] : 0;
            let add = 0;
            if (kind === 1) add = left;
            else if (kind === 2) add = up;
            else if (kind === 3) add = left + up >> 1;
            else if (kind === 4) {
                const p = left + up - corner, pa = Math.abs(p - left), pb = Math.abs(p - up), pc = Math.abs(p - corner);
                add = pa <= pb && pa <= pc ? left : pb <= pc ? up : corner;
            }
            out[line + i] = raw[line + i] + add & 255;
        }
    }
    return out;
}

async function pngRead(png) {
    const chunks = pngChunks(png), head = chunks[0][1];
    const width = be32(head, 0), height = be32(head, 4), depth = head[8], type = head[9], channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[type];
    if (!channels || head[12] && depth !== 8) return null;
    const stride = width * channels * depth + 7 >> 3, bpp = Math.max(1, channels * depth >> 3);
    const packed = await inflateZlib(concat(chunks.filter(c => c[0] === "IDAT").map(c => c[1])));
    if (!head[12]) return {chunks, width, height, depth, type, channels, stride, rows: unfilter(packed, height, stride, bpp)};
    const rows = new Uint8Array((stride + 1) * height), fixed = new Uint8Array(head);
    let at = 0;
    for (const [x0, y0, dx, dy] of [[0, 0, 8, 8], [4, 0, 8, 8], [0, 4, 4, 8], [2, 0, 4, 4], [0, 2, 2, 4], [1, 0, 2, 2], [0, 1, 1, 2]]) {
        const w = Math.ceil((width - x0) / dx), h = Math.ceil((height - y0) / dy);
        if (w <= 0 || h <= 0) continue;
        const size = (w * bpp + 1) * h, pass = unfilter(packed.subarray(at, at + size), h, w * bpp, bpp);
        at += size;
        for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
            rows.set(pass.subarray(y * (w * bpp + 1) + 1 + x * bpp, y * (w * bpp + 1) + 1 + (x + 1) * bpp), (y0 + y * dy) * (stride + 1) + 1 + (x0 + x * dx) * bpp);
        }
    }
    fixed[12] = 0;
    return {chunks: chunks.map((c, i) => i ? c : ["IHDR", fixed]), width, height, depth, type, channels, stride, rows, rebuilt: true};
}

function pngRgba(image) {
    const {width, height, depth, type, channels, stride, rows, chunks} = image;
    if (depth === 16) return null;
    const out = new Uint8Array(width * height * 4), palette = chunks.find(c => c[0] === "PLTE")?.[1], alpha = chunks.find(c => c[0] === "tRNS")?.[1];
    for (let y = 0; y < height; y++) {
        const line = y * (stride + 1) + 1;
        for (let x = 0; x < width; x++) {
            const o = (y * width + x) * 4;
            if (type === 3 || type === 0) {
                const v = depth === 8 ? rows[line + x] : rows[line + (x * depth >> 3)] >> 8 - depth - (x * depth & 7) & (1 << depth) - 1;
                if (type === 3) out.set([palette[v * 3], palette[v * 3 + 1], palette[v * 3 + 2], alpha && v < alpha.length ? alpha[v] : 255], o);
                else { const g = v * 255 / ((1 << depth) - 1) | 0; out.set([g, g, g, alpha && u16(alpha, 0) >> 8 === v ? 0 : 255], o); }
            } else {
                const p = line + x * channels;
                if (type === 2) out.set([rows[p], rows[p + 1], rows[p + 2], 255], o);
                else if (type === 6) out.set(rows.subarray(p, p + 4), o);
                else out.set([rows[p], rows[p], rows[p], rows[p + 1]], o);
            }
        }
    }
    return out;
}

function brightenTower(rgba, width, height) {
    const perRow = width >> 3;
    for (let tile = 0; tile < perRow * (height >> 3); tile++) {
        if (tile % 30 > 5) continue;
        const x0 = tile % perRow * 8, y0 = (tile / perRow | 0) * 8;
        for (let y = y0; y < y0 + 8; y++) for (let x = x0; x < x0 + 8; x++) {
            const o = (y * width + x) * 4, r = rgba[o], g = rgba[o + 1], b = rgba[o + 2];
            const gray = (2 * Math.max(r, g, b) + (r * 77 + g * 150 + b * 29 >> 8)) / 3 | 0;
            if (rgba[o + 3] && gray >= 15 && gray <= 44) {
                const k = TOWER_BG_GRAY / gray, lift = v => Math.min(255, pyRound(v * k));
                rgba[o] = lift(r); rgba[o + 1] = lift(g); rgba[o + 2] = lift(b);
            }
        }
    }
}
const pyRound = v => { const f = Math.floor(v), d = v - f; return d > 0.5 || (d === 0.5 && f % 2) ? f + 1 : f; };

export async function pngPixels(png) {
    const image = await pngRead(png);
    return {width: image.width, height: image.height, type: image.type, depth: image.depth, rgba: pngRgba(image)};
}

// A PNG as the device likes it: a palette image where that loses nothing, and pixel data stored rather than deflated where that costs little
export async function pngForDevice(png, name) {
    const image = await pngRead(png);
    if (!image) return png;
    let chunks = image.chunks, rows = image.rows, size = png.length;
    let rgba = (image.type === 2 || image.type === 6) && image.depth === 8 || name === "graphics/tiles3.png" ? pngRgba(image) : null;
    if (rgba && name === "graphics/tiles3.png") brightenTower(rgba, image.width, image.height);
    if (rgba) {
        const pixels = new Uint32Array(rgba.buffer, rgba.byteOffset, image.width * image.height), seen = new Set(pixels);
        if (pixels.length >= 1024 && seen.size <= 256) {
            const order = [...seen].map(v => [v & 255, v >> 8 & 255, v >> 16 & 255, v >>> 24, v]).sort((a, b) => a[0] - b[0] || a[1] - b[1] || a[2] - b[2] || a[3] - b[3]);
            const index = new Map(order.map((c, i) => [c[4], i])), bits = order.length <= 2 ? 1 : order.length <= 4 ? 2 : order.length <= 16 ? 4 : 8;
            const stride = image.width * bits + 7 >> 3;
            rows = new Uint8Array((stride + 1) * image.height);
            for (let y = 0; y < image.height; y++) for (let x = 0; x < image.width; x++) {
                rows[y * (stride + 1) + 1 + (x * bits >> 3)] |= index.get(pixels[y * image.width + x]) << 8 - bits - (x * bits & 7);
            }
            const head = new Uint8Array(image.chunks[0][1]);
            head[8] = bits; head[9] = 3; head[12] = 0;
            chunks = [["IHDR", head], ["PLTE", Uint8Array.from(order.flatMap(c => c.slice(0, 3)))]];
            if (order.some(c => c[3] !== 255)) chunks.push(["tRNS", Uint8Array.from(order.map(c => c[3]))]);
            chunks.push(["IDAT", null], ["IEND", new Uint8Array(0)]);
            size = 0;
        } else if (name === "graphics/tiles3.png") {
            const head = new Uint8Array(image.chunks[0][1]);
            head[8] = 8; head[9] = 6; head[12] = 0;
            rows = new Uint8Array((image.width * 4 + 1) * image.height);
            for (let y = 0; y < image.height; y++) rows.set(rgba.subarray(y * image.width * 4, (y + 1) * image.width * 4), y * (image.width * 4 + 1) + 1);
            chunks = [["IHDR", head], ["IDAT", null], ["IEND", new Uint8Array(0)]];
            size = 0;
        }
    }
    for (let y = 0, step = rows.length / image.height; y < image.height; y++) rows[y * step] = 0;
    const build = idat => { let done = false; return pngBuild(chunks.filter(c => c[0] !== "IDAT" || !done && (done = true)).map(c => c[0] === "IDAT" ? ["IDAT", idat] : c)); };
    const stored = build(zlibStored(rows));
    if (!size) {
        const packed = build(await deflateZlib(rows));
        return stored.length <= 3 * packed.length ? stored : packed;
    }
    return stored.length <= 3 * size || image.rebuilt ? stored : png;
}

function blobTracks(blob, group) {
    const entries = [];
    let offset = 128 * 60;
    for (let slot = 0; slot < 128; slot++) {
        const at = slot * 60, length = u32(blob, at + 52) | 0;
        if (blob[at + 56] !== 1 || length < 1) continue;
        const raw = blob.subarray(at, at + 48), name = text.decode(raw.subarray(0, raw.indexOf(0) < 0 ? 48 : raw.indexOf(0))).replace(/^data\//, "");
        entries.push({name, bytes: blob.subarray(offset, Math.min(blob.length, offset + length))});
        offset += length;
    }
    const ordered = [], used = new Set();
    TRACK_NAMES.forEach((stem, index) => {
        const entry = entries.find(e => e.name === `music/${stem}.ogg`);
        if (entry) { ordered.push({index, group, ...entry}); used.add(entry.name); }
    });
    let next = TRACK_NAMES.length;
    for (const entry of entries) if (!used.has(entry.name)) { used.add(entry.name); ordered.push({index: next++, group, ...entry}); }
    return ordered;
}

export function oggInfo(ogg) {
    const packets = [];
    let at = 0, partial = [], last = 0n;
    while (at + 27 <= ogg.length && text.decode(ogg.subarray(at, at + 4)) === "OggS") {
        const segments = ogg[at + 26], granule = new DataView(ogg.buffer, ogg.byteOffset + at + 6, 8).getBigInt64(0, true);
        if (granule >= 0n) last = granule;
        let body = at + 27 + segments;
        for (let s = 0; s < segments; s++) {
            const n = ogg[at + 27 + s];
            if (packets.length < 2) {
                partial.push(ogg.subarray(body, body + n));
                if (n < 255) { packets.push(concat(partial)); partial = []; }
            }
            body += n;
        }
        at = body;
    }
    if (packets.length < 2 || packets[0][0] !== 1 || text.decode(packets[0].subarray(1, 7)) !== "vorbis") throw new Error("not an Ogg Vorbis file");
    const rate = u32(packets[0], 12), tags = {}, c = packets[1];
    let p = 7 + 4 + u32(c, 7);
    for (let n = u32(c, p), q = p + 4; n > 0; n--) {
        const size = u32(c, q), [key, ...rest] = text.decode(c.subarray(q + 4, q + 4 + size)).split("=");
        tags[key] = rest.join("=");
        q += 4 + size;
    }
    return {rate, tags, duration: Number(last) / rate};
}

function loopOf(info) {
    const values = {};
    for (const [key, value] of Object.entries(info.tags)) {
        const name = key.toUpperCase().replace(/[-_]/g, "");
        if (["LOOPSTART", "LOOPLENGTH", "LOOPEND"].includes(name)) values[name] = value.trim();
    }
    const position = t => {
        if (/^\d+$/.test(t)) return Number(t) / info.rate;
        const m = /^(?:(\d+):)?(\d+):(\d+(?:\.\d+)?)$/.exec(t);
        if (!m || (m[1] !== undefined && Number(m[2]) >= 60) || Number(m[3]) >= 60) return null;
        return Number(m[1] || 0) * 3600 + Number(m[2]) * 60 + Number(m[3]);
    };
    if (!("LOOPSTART" in values) || info.rate <= 0) return null;
    const start = position(values.LOOPSTART);
    if (start === null) return null;
    let end = info.duration;
    if ("LOOPLENGTH" in values && !/^\d+$/.test(values.LOOPLENGTH)) return null;
    if ("LOOPEND" in values) end = position(values.LOOPEND);
    else if ("LOOPLENGTH" in values) end = start + Number(values.LOOPLENGTH) / info.rate;
    return end === null || end <= start ? null : {start, end};
}

const STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190,
    209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749,
    3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767];
const STEP_MOVE = [-1, -1, -1, -1, 2, 4, 6, 8];

// Mono 16-bit samples to a Playdate audio file: 4-bit IMA ADPCM in 1024-byte blocks, the first sample of a byte in its high half
export function pdaFromPcm(pcm, rate) {
    const perBlock = (BLOCK - 4) * 2 + 1, blocks = Math.ceil(pcm.length / perBlock);
    const tail = pcm.length - (blocks - 1) * perBlock, size = blocks ? (blocks - 1) * BLOCK + 4 + (tail >> 1) : 0;
    const out = new Uint8Array(18 + size);
    out.set(new TextEncoder().encode("Playdate AUD"));
    out[12] = rate & 255; out[13] = rate >> 8 & 255; out[14] = rate >> 16; out[15] = 4; out[16] = BLOCK & 255; out[17] = BLOCK >> 8;
    let index = 0, at = 18;
    for (let start = 0; start < pcm.length; start += perBlock) {
        let predictor = pcm[start];
        out[at] = predictor & 255; out[at + 1] = predictor >> 8 & 255; out[at + 2] = index; out[at + 3] = 0;
        at += 4;
        const end = Math.min(pcm.length, start + perBlock);
        for (let i = start + 1, high = true; i < end; i++, high = !high) {
            const step = STEPS[index];
            let diff = pcm[i] - predictor, code = 0, delta = step >> 3;
            if (diff < 0) { code = 8; diff = -diff; }
            if (diff >= step) { code |= 4; diff -= step; delta += step; }
            if (diff >= step >> 1) { code |= 2; diff -= step >> 1; delta += step >> 1; }
            if (diff >= step >> 2) { code |= 1; delta += step >> 2; }
            predictor = Math.max(-32768, Math.min(32767, predictor + (code & 8 ? -delta : delta)));
            index = Math.max(0, Math.min(88, index + STEP_MOVE[code & 7]));
            if (high) out[at] = code << 4;
            else out[at++] |= code;
        }
        if ((end - start - 1) & 1) at++;
    }
    return out;
}

// The game's files, from data.zip itself or from the zip of a whole copy of the game, which carries data.zip somewhere inside
export async function gameData(zipBytes) {
    const files = unzip(zipBytes), isData = f => f.has(BLOBS.music) && f.has("graphics/tiles.png");
    if (isData(files)) return files;
    for (const [name, read] of files) {
        if (name.split("/").pop().toLowerCase() !== "data.zip") continue;
        const inner = unzip(await read());
        if (isData(inner)) return inner;
    }
    throw new Error("no VVVVVV data found: choose data.zip, or the zip of the game that contains it");
}

const toPcm = floats => Int16Array.from(floats, v => Math.max(-32768, Math.min(32767, Math.round(v * 32768))));

// dataZip, baseZip: Uint8Array; decode(bytes, rate) resolves to mono Float32Array samples at that rate; returns the bundle as a zip Blob
export async function inject(dataZip, baseZip, decode, log = () => {}) {
    const data = await gameData(dataZip), out = [], base = unzip(baseZip);
    for (const [name, read] of base) out.push([name, await read()]);
    const loops = {};
    for (const [name, read] of data) {
        const parts = name.split("/");
        if (base.has(name)) continue;
        if (name === "VVVVVV.png") out.push([name, await read()]);
        else if (parts.length === 2 && parts[0] === "graphics" && name.endsWith(".png")) out.push([name, await pngForDevice(await read(), name)]);
        else if (parts.length === 2 && parts[0] === "levels" && name.endsWith(".vvvvvv")) out.push([name, await read()]);
        else if (parts.length === 2 && parts[0] === "sounds" && name.endsWith(".wav")) {
            const pcm = toPcm(await decode(await read(), SOUND_RATE));
            out.push([name.replace(/\.wav$/, ".pda"), pdaFromPcm(pcm, SOUND_RATE)]);
            log(name, out.at(-1)[0], pcm);
            continue;
        }
        log(name);
    }
    for (const [group, blobName] of Object.entries(BLOBS)) {
        if (!data.has(blobName)) continue;
        for (const track of blobTracks(await data.get(blobName)(), group)) {
            const info = oggInfo(track.bytes), loop = loopOf(info);
            if (loop) (loops[group] ||= []).push(`${track.index} ${loop.start.toFixed(6)} ${loop.end.toFixed(6)}`);
            const pcm = toPcm(await decode(track.bytes, MUSIC_RATE));
            out.push([`${group}/${track.index}.pda`, pdaFromPcm(pcm, MUSIC_RATE)]);
            log(track.name, out.at(-1)[0], pcm);
        }
        if (loops[group]) out.push([`${group}/loops.txt`, new TextEncoder().encode(loops[group].join("\n") + "\n")]);
    }
    out.sort((a, b) => a[0] < b[0] ? -1 : 1);
    log("packing");
    return zip(out.map(([name, bytes]) => [`VVVVVV.pdx/${name}`, bytes]));
}

export async function browserDecode(bytes, rate) {
    const context = new OfflineAudioContext(1, 1, rate);
    const audio = await context.decodeAudioData(bytes.slice().buffer);
    const mono = new Float32Array(audio.length);
    for (let c = 0; c < audio.numberOfChannels; c++) {
        const channel = audio.getChannelData(c);
        for (let i = 0; i < mono.length; i++) mono[i] += channel[i] / audio.numberOfChannels;
    }
    return mono;
}
