// Browser boundaries for the sandboxed JavaScriptCore test.
const localStorage = {};
const crypto = {randomUUID: () => attempt};
const setTimeout = (callback, ms) => {
  const timer = {callback};
  later(() => timer.callback?.(), ms);
  return timer;
};
function clearTimeout(timer) { if (timer) delete timer.callback; }
const sleep = ms => new Promise(resolve => later(resolve, ms));
const assert = (condition, label) => { if (!condition) throw Error(label); };
let connect, message, disconnect, confirm, comparison, finished;
const popup = {
  sender: {url: 'main.html'}, name: profile,
  onDisconnect: {addListener(fn) { disconnect = fn; }},
  onMessage: {addListener(fn) { confirm = fn; }},
  postMessage(reply) { comparison = reply; },
};
const chrome = {
  runtime: {
    getURL: file => file,
    onConnect: {addListener(fn) { connect = fn; }},
    onMessage: {addListener(fn) { message = fn; }},
    sendNativeMessage: (_, request) => new Promise(resolve => nativeMessage(request, reply => {
      if (request.cmd === 'pair') finished = reply.status;
      resolve(reply);
    })),
  },
  tabs: {query: async () => [{id: 2, url: host ? 'https://' + host + '/login' : undefined}]},
  scripting: {executeScript: async ({target, func, args}) => {
    const results = [];
    for (const [documentId, frame] of Object.entries(frames)) {
      if (!target.allFrames && !target.documentIds.includes(documentId)) continue;
      if (args[1]) recipients.push(documentId);
      self = frame;
      results.push({documentId, result: func(...args)});
    }
    return results;
  }},
};
let host = 'login.example.com', self;
class URL {
  constructor(url) {
    const [, protocol, hostname] = /^(https:)[/][/]([^/]+)/.exec(url);
    Object.assign(this, {protocol, hostname, origin: protocol + '//' + hostname});
  }
}
class Event { constructor(type) { this.type = type; } }
const document = {querySelectorAll: () => self.inputs};
const field = (visible = true) => ({
  type: 'password', value: '', events: [], checkVisibility: () => visible,
  dispatchEvent(event) { this.events.push(event.type); },
});
const origin = 'https://login.example.com';
const recipients = [];
const frames = {
  main: {origin, inputs: [field(false), field()]},
  same: {origin, inputs: [field()]},
  foreign: {origin: 'https://other.test', inputs: [field()]},
  sandbox: {origin: 'null', inputs: [field()]},
  hidden: {origin, inputs: [field(false)]},
};
const ask = cmd => new Promise(resolve => message({cmd, profile, id: entry}, popup.sender, resolve));
async function test() {
  assert(manifest.commands._execute_action.suggested_key.mac === 'Command+Y', 'shortcut');
  if (mode === 'read') {
    localStorage.pendingPair = attempt;
    assert((await ask('list')).status === 'paired', 'reopened result');
    host = '';
    assert((await ask('list')).status === 'unsupported_page', 'paired without a website');
    host = 'login.example.com';
    assert((await ask('list')).entries.length === 2, 'list');
    host = 'example.com.evil.test';
    assert((await ask('list')).entries.length === 0, 'host mismatch');
    assert((await ask('fill')).status === 'no_field', 'wrong origin');
    host = 'login.example.com';
    assert((await ask('fill')).status === 'filled', 'fill');
    assert(recipients.join(',') === 'main,same', 'documentIds');
    assert(frames.main.inputs[0].value === '' && frames.main.inputs[1].value === 'second', 'hidden field');
    assert(frames.same.inputs[0].value === 'second' && frames.same.inputs[0].events.join() === 'input,change', 'iframe events');
    assert(frames.foreign.inputs[0].value === '' && frames.sandbox.inputs[0].value === '', 'foreign origin');
    return;
  }

  assert((await ask('list')).status === 'unpaired', 'unpaired');
  host = '';
  assert((await ask('list')).status === 'unpaired', 'pair without a website');
  connect(popup);
  while (!comparison && !finished) await sleep(20);
  assert(comparison?.status === 'compare' && /^\d{6}$/.test(comparison.code), 'compare');
  displayCode(comparison.code);
  if (mode === 'pair') {
    await sleep(30000);
    assert(!finished, 'pair must remain pending for 30 seconds');
    confirm('confirm');
  }
  disconnect();
  if (mode === 'pair') assert(localStorage.pendingPair === attempt, 'pending result');
  while (!finished) await sleep(20);
  assert(finished === (mode === 'pair' ? 'paired' : 'pair_failed'), 'pair result');
}
