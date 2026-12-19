// node web/test.mjs DATA_ZIP BASE_ZIP REFERENCE_PDX OUT_ZIP [BROWSER_ZIP]: runs the injector with ffmpeg as the decoder and compares its bundle, or one a browser made, with a built one
import {readFileSync, writeFileSync, readdirSync, statSync} from "node:fs";
import {spawnSync} from "node:child_process";
import {join} from "node:path";
import {inject, unzip, pngPixels} from "./inject.js";

const [dataPath, basePath, reference, outPath, browserZip] = process.argv.slice(2);
const decode = async (bytes, rate) => {
    const run = spawnSync("ffmpeg", ["-v", "error", "-i", "pipe:0", "-f", "f32le", "-ac", "1", "-ar", String(rate), "pipe:1"], {input: bytes, maxBuffer: 1 << 30});
    if (run.status !== 0) throw new Error(run.stderr.toString());
    return new Float32Array(run.stdout.buffer, run.stdout.byteOffset, run.stdout.length >> 2);
};
const started = Date.now();
const source = new Map();
const blob = await inject(new Uint8Array(readFileSync(dataPath)), new Uint8Array(readFileSync(basePath)), decode, (name, out, pcm) => out && source.set(out, pcm));
let made = new Uint8Array(await blob.arrayBuffer());
writeFileSync(outPath, made);
if (browserZip) made = new Uint8Array(readFileSync(browserZip));
console.log(`bundle ${made.length} bytes in ${Date.now() - started} ms`);

const walk = dir => readdirSync(dir).flatMap(n => statSync(join(dir, n)).isDirectory() ? walk(join(dir, n)) : [join(dir, n)]);
const wanted = new Map(walk(reference).map(p => [p.slice(reference.length + 1), p]).filter(([n]) => n !== "pdex.so"));
const got = unzip(made);
const names = [...got.keys()].map(n => n.replace(/^VVVVVV\.pdx\//, ""));
console.log("missing:", [...wanted.keys()].filter(n => !names.includes(n)).join(" ") || "none", "| extra:", names.filter(n => !wanted.has(n)).join(" ") || "none");

const pcmOf = pda => {
    const steps = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767];
    const out = [], block = pda[16] | pda[17] << 8;
    for (let at = 18; at < pda.length; at += block) {
        let p = (pda[at] | pda[at + 1] << 8) << 16 >> 16, index = pda[at + 2];
        out.push(p);
        for (let i = at + 4; i < Math.min(pda.length, at + block); i++) for (const code of [pda[i] >> 4, pda[i] & 15]) {
            const step = steps[index];
            let d = step >> 3;
            if (code & 4) d += step; if (code & 2) d += step >> 1; if (code & 1) d += step >> 2;
            p = Math.max(-32768, Math.min(32767, p + (code & 8 ? -d : d)));
            index = Math.max(0, Math.min(88, index + [-1, -1, -1, -1, 2, 4, 6, 8][code & 7]));
            out.push(p);
        }
    }
    return out;
};
let same = 0, pngSame = 0, pngDiffer = [], audio = [], other = [], kinds = [];
for (const [name, path] of wanted) {
    const read = got.get(`VVVVVV.pdx/${name}`);
    if (!read) continue;
    const mine = await read(), theirs = new Uint8Array(readFileSync(path));
    if (mine.length === theirs.length && mine.every((v, i) => v === theirs[i])) { same++; continue; }
    if (name.endsWith(".png")) {
        const a = await pngPixels(mine), b = await pngPixels(theirs);
        (a.width === b.width && a.height === b.height && a.rgba.every((v, i) => v === b.rgba[i]) ? () => pngSame++ : () => pngDiffer.push(name))();
        kinds.push(`${name.split("/").pop()}:${a.type}/${a.depth}${mine.length > 4 * a.width * a.height / 5 ? "s" : "z"} vs ${b.type}/${b.depth}${theirs.length > 4 * b.width * b.height / 5 ? "s" : "z"}`);
    } else if (name.endsWith(".pda")) {
        const a = pcmOf(mine), b = pcmOf(theirs), n = Math.min(a.length, b.length);
        const pcm = source.get(name), snr = x => { let s = 0, e = 0; for (let i = 0; i < Math.min(n, pcm.length); i++) { s += pcm[i] * pcm[i]; e += (x[i] - pcm[i]) ** 2; } return 10 * Math.log10(s / (e || 1)); };
        audio.push({name, header: mine.subarray(0, 18).every((v, i) => v === theirs[i]), samples: [a.length, b.length], snr: snr(a), theirs: snr(b)});
    } else other.push(name);
}
console.log(`${same} files identical; ${pngSame} PNGs with the same pixels in a different encoding; PNGs with different pixels: ${pngDiffer.join(" ") || "none"}; other differing files: ${other.join(" ") || "none"}`);
const snrs = audio.map(a => a.snr).sort((x, y) => x - y), ref = audio.map(a => a.theirs).sort((x, y) => x - y);
console.log(`${audio.length} audio files encoded differently: headers equal ${audio.every(a => a.header)}, sample counts equal ${audio.filter(a => a.samples[0] === a.samples[1]).length}/${audio.length}`);
console.log(`signal to noise against the decoded source: this encoder ${snrs[0]?.toFixed(1)} to ${snrs.at(-1)?.toFixed(1)} dB (median ${snrs[snrs.length >> 1]?.toFixed(1)}), the reference bundle ${ref[0]?.toFixed(1)} to ${ref.at(-1)?.toFixed(1)} dB (median ${ref[ref.length >> 1]?.toFixed(1)}); worse than the reference by over 1 dB: ${audio.filter(a => a.snr < a.theirs - 1).map(a => a.name).join(" ") || "none"}`);
console.log("png kinds (type/depth, s stored, z deflated), mine vs reference:", kinds.join(", "));
console.log(audio.filter(a => a.samples[0] !== a.samples[1]).slice(0, 4).map(a => `${a.name} ${a.samples}`).join("; "));
