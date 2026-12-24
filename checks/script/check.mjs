// Copyright 2026 Geert Bevin (gbevin[remove] at uwyn dot com)
// Licensed under the Apache License, Version 2.0 (the "License")

// Checks what RIFE2's script of the pages does in a web view of Apple and of
// Android, with the little of a page that it uses made up here.
//
//   node checks/script/check.mjs path/to/rife2-native-app.js
import assert from 'node:assert/strict';
import fs from 'node:fs';
import vm from 'node:vm';

const source = fs.readFileSync(process.argv[2], 'utf8');

// a page with the script's tag, in an app of a platform, with what the app says of itself
function page(platform, host, viewport = 'width=device-width', asked) {
    const sent = [];
    const classes = new Set();
    const meta = {content: viewport, setAttribute(name, value) { this[name] = value; }};
    const window = {
        document: {
            currentScript: {dataset: {platform: platform}},
            documentElement: {classList: {add: (...added) => added.forEach(each => classes.add(each))}},
            querySelector: selector => selector === 'meta[name=viewport]' ? meta : null
        },
        URL: URL,
        Blob: Blob,
        File: File,
        FormData: FormData,
        Headers: Headers,
        // node has no page that an address can be relative to
        Request: class extends Request {
            constructor(input, init) {
                super(typeof input === 'string' ? new URL(input, 'https://site.invalid/') : input, init);
            }
        },
        asked: [],
        location: {href: 'https://site.invalid/', protocol: 'https:', host: 'site.invalid'},
        sent: sent,
        classes: classes,
        meta: meta
    };
    if (host !== undefined) {
        window.rife2NativeAppHost = host;
    }
    if (asked !== undefined) {
        window.Rife2NativeAppHost = {told: () => asked};
    }
    if (platform === 'android') {
        window.Rife2NativeApp = {addEventListener() {}, postMessage: said => sent.push(JSON.parse(said))};
    } else {
        // a message of Apple is a copy of its data, which a function can't be
        window.webkit = {messageHandlers: {rife2: {postMessage: said => {
            if (typeof said.data === 'function') {
                throw new Error('DataCloneError');
            }
            sent.push(said);
        }}}};
    }
    window.window = window;
    const context = vm.createContext(window);
    // what the script changes of Android's web view
    vm.runInContext('var HTMLAnchorElement = function() {}; HTMLAnchorElement.prototype.click = function() {};' +
        'var XMLHttpRequest = function() {}; XMLHttpRequest.prototype = {open() { this.readyState = XMLHttpRequest.OPENED; }, send(body) { asked.push(body); },' +
        'setRequestHeader(name, value) { asked.push(name + ": " + value); }, abort() { this.readyState = 0; }}; XMLHttpRequest.OPENED = 1;' +
        'var HTMLFormElement = function() {}; HTMLFormElement.prototype.submit = function() {};' +
        'var navigator = {}; var URL = globalThis.URL; var addEventListener = function() {}; var history = {replaceState() {}}; var fetch = function(input, init) { asked.push([input, init]); };', context);
    vm.runInContext(source, context);
    return window;
}

// an app that tells a page what it hears
for (const platform of ['ios', 'android']) {
    const app = page(platform, {protocol: 1, heard: ['people'], zooms: false});
    const native = app.rife2NativeApp;
    assert.equal(native.platform, platform);
    assert.equal(native.protocol, 1);
    assert.equal(native.hears('people'), true);
    assert.equal(native.hears('elsewhere'), false);
    assert.equal(native.tell('people', {saved: 2}), true);
    assert.equal(native.tell('elsewhere', 'x'), false);
    assert.equal(native.tell('people'), true);
    assert.deepEqual(app.sent.map(said => JSON.parse(JSON.stringify(said))),
        [{action: 'tell', name: 'people', data: {saved: 2}}, {action: 'tell', name: 'people', data: null}]);

    // what the app tells the page
    const heard = [];
    assert.equal(native.told('chart', 1), false);
    native.on('chart', data => heard.push(data));
    assert.equal(native.told('chart', 2), true);
    native.on('chart', null);
    assert.equal(native.told('chart', 3), false);
    assert.equal(JSON.stringify(heard), '[2]');
    assert.ok(Object.isFrozen(native));
    assert.ok(app.classes.has('in-app') && app.classes.has('on-' + platform));
}

// what a message can't carry isn't told
assert.equal(page('ios', {protocol: 1, heard: ['people']}).rife2NativeApp.tell('people', () => 1), false);

// an app of before the protocol hears nothing of the page's own
const old = page('ios');
assert.equal(old.rife2NativeApp.protocol, 0);
assert.equal(old.rife2NativeApp.hears('people'), false);
assert.equal(old.rife2NativeApp.tell('people', 1), false);
assert.equal(old.sent.length, 0);

// an older web view of Android has the app say what it hears when it's asked
const older = page('android', undefined, 'width=device-width', JSON.stringify({protocol: 1, heard: ['people']}));
assert.equal(older.rife2NativeApp.protocol, 1);
assert.equal(older.rife2NativeApp.hears('people'), true);
assert.equal(page('android', undefined, 'width=device-width', 'not json').rife2NativeApp.hears('people'), false);
// what was added at the start of the page wins
assert.equal(page('android', {protocol: 1, heard: []}, 'width=device-width', JSON.stringify({protocol: 1, heard: ['people']})).rife2NativeApp.hears('people'), false);

// a page keeps its size unless the app says that it zooms
assert.match(page('ios', {protocol: 1, heard: []}).meta.content, /user-scalable=no/);
assert.equal(page('ios', {protocol: 1, heard: [], zooms: true}).meta.content, 'width=device-width');
assert.equal(page('android', {protocol: 1, heard: []}).meta.content, 'width=device-width');

// printing goes to the app
const printing = page('ios', {protocol: 1, heard: []});
printing.print();
assert.equal(JSON.stringify(printing.sent), '[{"action":"print"}]');

// what a script posts with a file in it goes as its bytes on Apple, where a web view leaves it out
const posting = page('ios', {protocol: 1, heard: []});
const file = new File(['made here'], 'a.txt', {type: 'text/x-made'});
const form = new FormData();
form.append('title', 'x');
form.append('file', file);
await posting.fetch('/a', {method: 'POST', body: form, headers: {'X-Said': '1'}});
await posting.fetch('https://site.invalid/b', {method: 'PUT', body: file});
for (const [at, type, text] of [[0, /^multipart\/form-data; *boundary=/, /name="title"[^]*filename="a.txt"[^]*made here/], [1, /^text\/x-made$/, /^made here$/]]) {
    const [asked] = posting.asked[at];
    assert.match(asked.headers.get('content-type'), type);
    assert.match(await asked.clone().text(), text);
}
assert.equal(posting.asked[0][0].headers.get('x-said'), '1');
assert.ok((await posting.asked[0][0].text()).includes(posting.asked[0][0].headers.get('content-type').split('boundary=')[1]));
// what has no file in it, or goes elsewhere, is left as it is
for (const each of [['/c', {method: 'POST', body: 'x'}], ['/d', undefined]]) {
    await posting.fetch(...each);
    assert.equal(JSON.stringify(posting.asked.pop()), JSON.stringify([each[0], each[1]]));
}

const requested = (page, address, type) => {
    const request = new page.XMLHttpRequest();
    request.open('POST', address);
    if (type) {
        request.setRequestHeader('Content-Type', type);
    }
    page.asked.length = 0;
    return request;
};
const settled = () => new Promise(done => setTimeout(done, 20));
requested(posting, '/e').send(file);
await settled();
assert.equal(posting.asked[0], 'Content-Type: text/x-made');
assert.equal(new TextDecoder().decode(posting.asked[1]), 'made here');
requested(posting, '/f', 'text/x-mine').send(file);
await settled();
assert.equal(posting.asked.length, 1);
const given = requested(posting, '/g');
given.send(file);
given.abort();
await settled();
assert.equal(posting.asked.length, 0);
requested(posting, 'https://elsewhere.invalid/').send(file);
assert.equal(posting.asked[0], file);

console.log('The script of the pages does what it should on Apple and Android');
