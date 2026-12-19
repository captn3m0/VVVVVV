// node web/browser_test.mjs PAGE_URL DOWNLOAD_DIR [DEBUG_PORT] [FILE]: drives a headless Chromium started with --remote-debugging-port, gives the page FILE if named, waits for the bundle and saves it
const [pageUrl, downloadDir, port = "9333", file] = process.argv.slice(2);
const target = await (await fetch(`http://127.0.0.1:${port}/json/new?about:blank`, {method: "PUT"})).json();
const socket = new WebSocket(target.webSocketDebuggerUrl);
await new Promise(resolve => socket.addEventListener("open", resolve));
let next = 0;
const waiting = new Map();
socket.addEventListener("message", event => { const m = JSON.parse(event.data); waiting.get(m.id)?.(m); waiting.delete(m.id); });
const send = (method, params = {}) => new Promise(resolve => { waiting.set(++next, resolve); socket.send(JSON.stringify({id: next, method, params})); });
const evaluate = async expression => (await send("Runtime.evaluate", {expression, returnByValue: true, awaitPromise: true})).result?.result?.value;
await send("Page.setDownloadBehavior", {behavior: "allow", downloadPath: downloadDir});
await send("Page.enable");
if (process.env.NOVORBIS) {
    await send("Page.addScriptToEvaluateOnNewDocument", {source: "HTMLMediaElement.prototype.canPlayType = () => '';"});
}
await send("Page.navigate", {url: pageUrl});
if (file) {
    await new Promise(resolve => setTimeout(resolve, 1500));
    const root = (await send("DOM.getDocument")).result.root;
    const input = (await send("DOM.querySelector", {nodeId: root.nodeId, selector: "#file"})).result.nodeId;
    await send("DOM.setFileInputFiles", {files: [file], nodeId: input});
}
for (let waited = 0; ; waited += 2) {
    const state = await evaluate("document.body.dataset.done || ''");
    if (state) { console.log(`finished after about ${waited} s: ${state}; ${await evaluate("document.getElementById('status').textContent")}`); break; }
    if (waited > 600) { console.log("gave up:", await evaluate("document.getElementById('status').textContent")); break; }
    await new Promise(resolve => setTimeout(resolve, 2000));
}
console.log("link:", await evaluate("document.querySelector('#result a')?.textContent || 'none'"));
await evaluate("document.querySelector('#result a')?.click()");
await new Promise(resolve => setTimeout(resolve, 4000));
await send("Target.closeTarget", {targetId: target.id});
socket.close();
